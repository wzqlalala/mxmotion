#include "MotionTrial.h"
#include "UI/MotionMigrationVisuals.h"
#include "MotionExtentFit.h"
#include "MotionTrialGuide.h"
#include "mMechMainWindow.h"
#include "IRibbonHost.h"
#include "mGlobalSignals.h"
#include "TrialAdvanced.h"
#include "MotionPanelHub.h"
#include "mPanelHostProvider.h"
#include "mMeshData.h"
#include "mBrowserWindow.h"
#include "mViewTreeFunction.h"
#include "mTreeView.h"
#include "MotionResultArchive.h"
#include "MotionJsonBridge.h"
#include "MotionWorkbenchSignals.h"
#include "MotionSolverController.h"
#include "BaseMotionPrepare.h"
#include "NativeInitialPose.h"
#include "NativeMeasurementReplay.h"
#include "NativeBodyLoads.h"
#include "mMotionAnimationPanel.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QListWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QTextBrowser>
#include <QDesktopServices>
#include <QHeaderView>
#include <QTableWidget>
#include <QCheckBox>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QTimer>
#include <algorithm>
namespace MxMotionExt {
using namespace MotionOcc;
using Dialog = MechMainWindow::mFramelessDialog;
using Notice = MechMainWindow::mFramelessMessageBox;
static ModelData::mModelData* activeModel() {
    auto* v=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    return v?v->getModelData():nullptr;
}
// 更新扩展字段时无需重建各管理器，避免正在编辑的对象失效。
void refreshMonitorView(int id);
static void applyEdit(ModelData::mModelData* md, MotionModelRecord& rec, const NativeMotionDocument& doc) {
    const auto previous=rec.extDoc;
    auto oldFields=previous.root, newFields=doc.root;
    for (const auto& k:{"exportTime","measurementView"}){oldFields.remove(k);newFields.remove(k);}
    if (oldFields==newFields && doc.bodyPartBindings==previous.bodyPartBindings) {
        // 单位、关注和标注的更改无需重建模型树、几何及回路图。
        rec.extDoc=doc;
        refreshMonitorView(md->getModelDataID());
        return;
    }
    if (doc.root["motionData"]==rec.extDoc.root["motionData"] && doc.bodyPartBindings==rec.extDoc.bodyPartBindings) {
        rec.extDoc=doc;
    } else {
        if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
        auto results=std::move(rec.solvedResults);
        auto inputs=std::move(rec.solvedInputs);
        auto history=std::move(rec.history);
        auto undo=std::move(rec.undoEdits);
        auto redo=std::move(rec.redoEdits);
        auto assets=std::move(rec.embeddedAssets);
        auto cad=rec.sourceCadFilePath, path=rec.lastProjectOrJsonPath;
        loadDocumentIntoRecord(doc,md,rec);

        rec.sourceCadFilePath=cad;
        rec.lastProjectOrJsonPath=path;
        rec.embeddedAssets=std::move(assets);
        rec.undoEdits=std::move(undo);
        rec.redoEdits=std::move(redo);
        rec.history=std::move(history);
        for (const auto& pair:results) {
            auto input=inputs.find(pair.first);
            if (input==inputs.end() || !input->second || !pair.second) continue;
            // 导入后改参或更新来源时，旧解只作为历史对照，不能成为当前工况的新解。
            const bool revised=previous.root.contains("modelMigration") &&
                previous.root.value("modelMigration")!=doc.root.value("modelMigration");
            if (!revised && rec.scenarios.getData(pair.first))
                syncSolvedResultToScenario(md,rec,pair.first,*input->second,*pair.second);
            else rec.history.push_back({pair.second,input->second});
        }
    }
    applyAdvancedAssembly(md,rec.extDoc,previous);
    emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
}
// 导出时间由管理器每次同步生成，不能作为物理参数或撤销冲突的依据。
static bool sameEditingState(const NativeMotionDocument& a,const NativeMotionDocument& b) {
    auto x=a.root,y=b.root;
    x.remove("exportTime");y.remove("exportTime");
    return x==y && a.bodyPartBindings==b.bodyPartBindings;
}
void commitTrialEdit(ModelData::mModelData* md,const NativeMotionDocument& doc,const QString& label) {
    if(!md) return;
    auto& rec=mxMotionRecord(md);
    syncRecordToDocument(md,rec);
    if(sameEditingState(rec.extDoc,doc)) return;
    auto before=rec.extDoc;
    applyEdit(md,rec,doc);
    // 重建时几何关联会按模型的实际零件号重新排序，历史快照也使用同步后的状态。
    if(before.root["motionData"]!=doc.root["motionData"] || before.bodyPartBindings!=doc.bodyPartBindings)
        syncRecordToDocument(md,rec);
    rec.undoEdits.push_back({before,rec.extDoc,label});
    rec.redoEdits.clear();
}
bool canUndoTrialEdit(ModelData::mModelData* md,bool redo) {
    if(!md) return false;
    const auto& rec=mxMotionRecord(md);
    return !(redo ? rec.redoEdits : rec.undoEdits).empty();
}
bool undoTrialEdit(ModelData::mModelData* md,bool redo) {
    if(!md) return false;
    auto& rec=mxMotionRecord(md);
    syncRecordToDocument(md,rec);
    auto& source=redo?rec.redoEdits:rec.undoEdits;
    if(source.empty()) return false;
    auto edit=source.back();
    const auto& expected=redo?edit.before:edit.after;
    if(!sameEditingState(rec.extDoc,expected)) return false;
    const bool imported=edit.label==QStringLiteral("导入外部模型") &&
        edit.after.root.contains("modelMigration") && !edit.before.root.contains("modelMigration");
    if (imported) {
        QString reason;
        if (!Migration::restoreImportEdit(md,rec.extDoc,redo?edit.after:edit.before,redo,reason)) {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,reason,true);
            return false;
        }
    }
    source.pop_back();
    applyEdit(md,rec,redo?edit.after:edit.before);
    if (imported) {
        syncRecordToDocument(md,rec);
        (redo?edit.after:edit.before)=rec.extDoc;
        if (redo) fitLoadedGeometry();
    }
    (redo?rec.undoEdits:rec.redoEdits).push_back(std::move(edit));
    return true;
}
void seekTrialFrame(int sid,int frame,int contourCode) {
    auto* md=activeModel();
    if(!md || frame<0)return;
    const auto& solved=mxMotionRecord(md).solvedResults;
    auto it=solved.find(sid);
    if(it==solved.end() || !it->second || frame>=int(it->second->frames.size()))return;
    const double seconds=it->second->frames[frame].seconds;
    auto* hub=MotionPanelHub::instance();
    // 曲线拖动可能连续定位数百次，复用当前动画，避免每次重建并短暂回到首帧。
    auto* active=hub->activeAnimationPanel();
    if(!active || active->displayedFrameFor(sid)<0)hub->openAnimation(sid);
    if(auto* panel=hub->activeAnimationPanel()) {
        QMetaObject::invokeMethod(panel,"onPauseClicked",Qt::DirectConnection);
        // 逐节点包络定位要沿用选定场量，避免把应力峰值显示成弹性位移。
        if(contourCode>=0){
            panel->setFlexContourQuantity(contourCode);
            if(panel->flexContourQuantity()!=contourCode)
                MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                    QStringLiteral("当前柔性体组合无法显示所选物理量。已定位时刻，请核对云图类型。"),false);
        }
        // 使用曲线定位的原有入口，同时更新进度条、帧时间和视口。
        panel->setCurrentTime(seconds);
    }
}
QString trialFolder() {
    // 联试的目录、内置列表和练习首屏视角必须指向同一份资源。正常启动不接受此覆盖。
    if(QCoreApplication::arguments().contains("--measurement-trial")){
        const auto external=qEnvironmentVariable("MX_TRIAL_CASE_ROOT");
        if(!external.isEmpty())return QDir(external).absolutePath();
    }
    return QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("../docs/examples/measurement");
}
void guideImportedExercise(const QString& path) {
    const QDir dir(trialFolder());
    const QFileInfo file(path);
    if(file.canonicalPath().compare(dir.canonicalPath(),Qt::CaseInsensitive)!=0)return;
    QFile f(dir.filePath("练习目录.json"));
    if(!f.open(QIODevice::ReadOnly))return;
    for(const auto raw:QJsonDocument::fromJson(f.readAll()).array()) {
        const auto row=raw.toObject();
        if(file.fileName().compare(row["model"].toString(),Qt::CaseInsensitive)!=0)continue;
        auto* win=MechMainWindow::mMechMainWindow::getInstance();
        const auto view=row.value("viewDirection").toArray();
        if(view.size()==3 && view[0].isDouble() && view[1].isDouble() && view[2].isDouble())
            fitExerciseGeometry(view[0].toDouble(),view[1].toDouble(),view[2].toDouble());
        const auto page=row["page"].toString().trimmed();
        if(win && win->getRibbonHost() && !page.isEmpty())win->getRibbonHost()->switchToPage(page);
        // 复用信息窗口，方便在建模或回放时随时核对，不额外占用视口。
        auto* notes=MxFunctions::mGlobalSignals::getInstance();
        notes->outputMessageSig(row["title"].toString().toHtmlEscaped(),false);
        for(auto key:{"steps","expected"}) {
            const auto body=row[key].toString().trimmed();
            if(!body.isEmpty())notes->outputMessageSig((QString(key)=="steps"?QStringLiteral("操作步骤　"):QStringLiteral("结果核对　"))+body.toHtmlEscaped(),false);
        }
        break;
    }
}
void showTrialExercises(QWidget* parent) {
    QDir dir(trialFolder());
    QFile f(dir.filePath("练习目录.json"));
    const auto data=f.open(QIODevice::ReadOnly)?QJsonDocument::fromJson(f.readAll()).array():QJsonArray();
    if(data.isEmpty()){Notice::warning(parent,"试用练习","未找到练习目录，请检查随附的示例文件。");return;}
    Dialog dlg(parent);
    dlg.setWindowTitle("试用练习");
    dlg.setObjectName("mxTrialLibrary");
    dlg.resize(920,574);
    auto root=new QVBoxLayout;
    auto filter=new QLineEdit;
    filter->setPlaceholderText("搜索练习名称、分类、字段或文件名");
    auto list=new QListWidget;
    list->setObjectName("mxTrialExerciseList");
    filter->setObjectName("mxTrialFilter");
    auto info=new QTextBrowser;
    auto line=new QHBoxLayout;
    line->addWidget(list,4);line->addWidget(info,6);
    root->addWidget(filter);root->addLayout(line,1);
    auto buttons=new QDialogButtonBox;
    auto open=buttons->addButton("打开练习",QDialogButtonBox::AcceptRole);
    open->setObjectName("mxOpenExercise");
    auto folder=buttons->addButton("配套文件",QDialogButtonBox::ActionRole);
    buttons->addButton("取消",QDialogButtonBox::RejectRole);
    root->addWidget(buttons);
    dlg.setExternalLayout(root,true);
    for(const auto& v:data) {
        const auto row=v.toObject();
        auto* item=new QListWidgetItem(row["title"].toString(),list);
        item->setSizeHint(QSize(0,29));
        item->setToolTip(row["model"].toString());
    }
    QObject::connect(list,&QListWidget::currentRowChanged,&dlg,[=](int i){
        open->setEnabled(i>=0);
        info->clear(); if(i<0) return;
        const auto row=data.at(i).toObject();
        auto html=[&](QString k){return row[k].toString().toHtmlEscaped().replace("\n","<br>");};
        QStringList files;
        for(auto v:row["files"].toArray()) files.append(v.toString().toHtmlEscaped());
        info->setHtml(QString("<body style='font:10pt Microsoft YaHei;color:#243651'><h3>%1</h3><p style='color:#136ac9'>%2　·　%3</p><b>操作步骤</b><p>%4</p><b>预期结果</b><p>%5</p><b>工程及附件</b><p>%6</p><p>操作手册　%7</p></body>")
            .arg(html("title"),html("group"),html("feature"),html("steps"),html("expected"),html("model")+"<br>"+files.join("<br>"),html("manual")));
    });
    QObject::connect(filter,&QLineEdit::textChanged,&dlg,[=](const QString& s){
        int first=-1;
        for(int i=0;i<data.size();++i) {
            bool ok=QString::fromUtf8(QJsonDocument(data.at(i).toObject()).toJson()).contains(s.trimmed(),Qt::CaseInsensitive);
            list->item(i)->setHidden(!ok);
            if(ok && first<0)first=i;
        }
        list->setCurrentRow(first);
    });
    QObject::connect(folder,&QPushButton::clicked,&dlg,[dir]{QDesktopServices::openUrl(QUrl::fromLocalFile(dir.absolutePath()));});
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    QObject::connect(list,&QListWidget::itemDoubleClicked,&dlg,&QDialog::accept);
    list->setCurrentRow(0);
    if(dlg.exec()!=QDialog::Accepted || list->currentRow()<0) return;
    const QString file=data.at(list->currentRow()).toObject()["model"].toString();
    if(file!=QFileInfo(file).fileName() || !QFileInfo::exists(dir.filePath(file))){
        Notice::warning(parent,"试用练习","找不到工程文件 "+file);return;
    }
    auto* current=activeModel();
    if(!current || mxMotionRecord(current).hasAnyData() ||
       (current->getMeshData() && !current->getMeshData()->getAllPartIds().empty())) {
        MechMainWindow::mViewTreeFunction::newViewportModel();
        if(auto* tree=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree())tree->addModelBrowserTree();
        if(!activeModel() || current==activeModel()) {
            Notice::warning(parent,"试用练习","未能新建模型，已保留当前工程。");return;
        }
    }
    MotionPanelHub::instance()->importMotionJsonInteractive(dir.absoluteFilePath(file));
}
QByteArray trialSourceKey(const MotionOcc::NativeMotionDocument& doc,int scenario) {
    // 不参与物理计算的测量、显示偏好、名称及其他工况不改变本次解。
    auto root=doc.root;
    if (!root.contains("_resultGeometrySource"))
        root["_resultGeometrySource"]=QString();
    auto extensions=MotionOcc::bodyLoadInputs(root.value("pluginExtensions").toObject());
    if (extensions.isEmpty()) root.remove("pluginExtensions");
    else root["pluginExtensions"]=extensions;
    for(const auto& key:{"assemblyPositions","assemblyOffsets","assemblyDatums"}) {
        const auto field=root.value(key);
        if(field.isNull() || (field.isArray() && field.toArray().isEmpty()))root.remove(key);
    }
    const auto inputs=MotionOcc::inputMeasurements(doc,scenario);
    for(const auto& name:{"exportTime","measurementView","motionReferenceGeometry","motionVehicleDisplay","entityIdWatermarks","camera","preview","viewState"}) root.remove(name);
    auto data=root.value("motionData").toObject();
    for(const auto& group:data.keys()) {
        if(!data.value(group).isArray()) continue;
        QJsonArray records;
        for(const auto& v:data.value(group).toArray()) {
            if(!v.isObject()) { records.append(v);continue; }
            auto row=v.toObject();
            int id=row.value("id").toInt(-1);
            if(group=="scenarios" && id!=scenario) continue;
            // 求解副本已排除停用约束。重开归档后，保留在模型树中的同一批停用对象不应造成历史误判。
            if((group=="joints" || group=="couplings" || group=="drives") && !row.value("enabled").toBool(true)) continue;
            if(group=="sensors" && !inputs.contains(id)) continue;
            if(group=="sensors" && row.contains("surfaceRef") && !row.value("surfaceRef").toObject().isEmpty())
                row.remove("surfaceTriangles");
            if(group=="sensors" && !row.value("featureRefA").toObject().isEmpty()) row.remove("featureTrianglesA");
            if(group=="scenarios") for(const auto& key:{"curves","curveRequests","currentCurveRequest","xAxisCurveRequestId","trackedMarkerIds"}) row.remove(key);
            if(id>=0) row.remove("name");
            records.append(row);
        }
        data[group]=records;
    }
    data.remove("designOptimization");
    data.remove("curves");
    data.remove("curveRequests");
    root["motionData"]=data;
    QByteArray buffer;
    QDataStream stream(&buffer,QIODevice::WriteOnly);
    stream<<doc.bodyPartBindings;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QJsonDocument(root).toJson(QJsonDocument::Compact));
    hash.addData(buffer);
    return hash.result();
}

void showTrialHistory(QWidget* parent) {
    auto* md=activeModel();
    if(!md)return;
    auto& rec=mxMotionRecord(md);
    syncRecordToDocument(md,rec);
    std::vector<MotionModelRecord::Run> runs;
    for(const auto& kv:rec.solvedResults) {
        auto in=rec.solvedInputs.find(kv.first);
        if(kv.second && !kv.second->frames.empty() && in!=rec.solvedInputs.end() && in->second)
            runs.push_back({kv.second,in->second});
    }
    for(auto i=rec.history.rbegin();i!=rec.history.rend();++i)runs.push_back(*i);
    Dialog dlg(parent);dlg.setWindowTitle("求解记录");dlg.setObjectName("mxResultHistory");dlg.resize(980,590);
    auto root=new QVBoxLayout;
    auto table=new QTableWidget(int(runs.size()),6);
    table->setHorizontalHeaderLabels({"方案","运行编号","状态","终止原因","有效帧","末帧时间 (s)"});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    root->addWidget(table,3);
    QVector<bool> current;
    for(int i=0;i<int(runs.size());++i) {
        const auto& run=runs[i];
        const auto& r=*run.result;
        int id=r.scenarioId;
        const bool matches=!r.runId.isEmpty() && trialSourceKey(run.input->document,id)==trialSourceKey(rec.extDoc,id);
        current.append(matches);
        QString status=r.complete()?"完整":"部分";
        if(!matches)status.prepend("历史 · ");
        const QStringList cells{run.input->scenario.name,r.runId.left(8),status,terminationText(r.termination),
            QString::number(r.frames.size()),QString::number(r.frames.back().seconds,'g',10)};
        for(int j=0;j<cells.size();++j){
            auto item=new QTableWidgetItem(cells[j]);item->setToolTip(j==1?r.runId:cells[j]);table->setItem(i,j,item);
        }
    }
    auto details=new QTextBrowser;details->setObjectName("mxRunDetails");
    details->setPlaceholderText("完成一次求解后可查看有效帧、动作事件与终止原因。");
    root->addWidget(details,2);
    auto options=new QHBoxLayout;
    auto frame=new QSpinBox;frame->setObjectName("mxRunFrame");
    auto stamp=new QLabel;
    auto velocity=new QCheckBox("继承刚体速度");velocity->setChecked(true);
    auto repeat=new QCheckBox("重新执行动作时序");
    auto create=new QPushButton("由此帧新建工况");
    options->addWidget(new QLabel("有效帧"));options->addWidget(frame);options->addWidget(stamp);options->addStretch();
    options->addWidget(velocity);options->addWidget(repeat);options->addWidget(create);root->addLayout(options);
    auto note=new QLabel("历史运行保留至关闭工程。请另存需要保留的记录。新工况的时间与内部状态将重新初始化。");
    root->addWidget(note);
    auto box=new QDialogButtonBox;
    auto view=box->addButton("查看结果",QDialogButtonBox::ActionRole);
    auto locate=box->addButton("定位中止对象",QDialogButtonBox::ActionRole);
    auto save=box->addButton("另存归档",QDialogButtonBox::ActionRole);
    auto load=box->addButton("打开归档",QDialogButtonBox::ActionRole);
    auto close=box->addButton("关闭",QDialogButtonBox::RejectRole);
    root->addWidget(box);
    dlg.setExternalLayout(root,true);
    auto time=[&]{
        const int i=table->currentRow();
        if(i>=0 && frame->value()>0 && frame->value()<=int(runs[i].result->frames.size()))
            stamp->setText(QString("%1 s").arg(runs[i].result->frames[frame->value()-1].seconds,0,'g',10));
    };
    QString source;int object=-1;
    auto choose=[&]{
        int i=table->currentRow();source.clear();object=-1;
        for(auto* b:{view,save,locate,create})b->setEnabled(i>=0);
        if(i<0)return;
        const auto& r=*runs[i].result;
        QStringList lines{QString("运行编号　%1　　%2").arg(r.runId,terminationText(r.termination))};
        if(r.attemptedTime>=0)lines<<QString("最后尝试时间　%1 s").arg(r.attemptedTime,0,'g',12);
        for(auto v:r.events){
            const auto e=v.toObject();
            source=e["sourceType"].toString("drives");
            object=e["sourceId"].toInt(e["driveId"].toInt(-1));
            const auto name=runs[i].input->document.entity(source,object)["name"].toString();
            if(e.contains("measured"))lines<<QString("实测 %1 %2　触发阈值 %3 %2").arg(e["measured"].toDouble(),0,'g',10).arg(e["measurementUnit"].toString()).arg(e["threshold"].toDouble(),0,'g',10);
            lines<<QString("%1 s　%2　%3　%4").arg(e["time"].toDouble(),0,'g',10).arg(e["event"].toString(),name,e["reason"].toString(e["message"].toString()));
        }
        details->setPlainText((lines+r.diagnostics).join("\n"));
        frame->setRange(1,int(r.frames.size()));frame->setValue(int(r.frames.size()));time();
        locate->setEnabled(!r.complete() && object>=0 && !rec.extDoc.entity(source,object).isEmpty());
        create->setEnabled(current.at(i));
        create->setToolTip(current.at(i)?"以选中帧的位姿建立独立方案":"当前模型与运行输入不一致或缺少原始记录，请恢复模型或重新求解。");
    };
    QObject::connect(table,&QTableWidget::itemSelectionChanged,&dlg,choose);
    QObject::connect(frame,qOverload<int>(&QSpinBox::valueChanged),&dlg,time);
    for(auto* b:{view,locate,create,save,load})QObject::connect(b,&QPushButton::clicked,&dlg,[&,b]{
        if(activeModel()!=md){dlg.reject();return;}
        if(b==load){dlg.done(4);return;}
        int i=table->currentRow();if(i<0)return;
        const auto& run=runs[i];
        int sid=run.result->scenarioId;
        if(b==locate){dlg.done(3);return;}
        if(b==create) {
            QJsonObject sc;QString err;
            if(!current.at(i) || !scenarioFromFrame(rec.extDoc,*run.result,frame->value()-1,velocity->isChecked(),repeat->isChecked(),sc,err)){
                note->setText(err);return;
            }
            auto doc=rec.extDoc;
            auto data=doc.root["motionData"].toObject();auto group=data["scenarios"].toArray();
            int id=nextExtendedEntityId(doc,"scenarios");
            sc["id"]=id;sc["name"]=sc["name"].toString()+QString("  #%1").arg(id);
            group.append(sc);data["scenarios"]=group;doc.root["motionData"]=data;
            commitTrialEdit(md,doc,"按有效帧新建工况");dlg.done(5);object=id;return;
        }
        if(b==save){
            const QString file=QFileDialog::getSaveFileName(&dlg,"另存归档","运行_"+run.result->runId.left(8)+".mxmres","运动结果 (*.mxmres)");
            if(file.isEmpty())return;
            MotionModelRecord snapshot;
            snapshot.extDoc=run.input->document;
            snapshot.solvedResults[sid]=run.result;snapshot.solvedInputs[sid]=run.input;
            QString err;
            note->setText(MotionResultArchive::saveToFile(file,md,snapshot,&err,sid)?"已保存　"+file:err);return;
        }
        if(!rec.scenarios.getData(sid)){note->setText("原方案已删除，可另存归档。");return;}
        rec.history.erase(std::remove_if(rec.history.begin(),rec.history.end(),[&](const auto& r){return r.result==run.result;}),rec.history.end());
        syncSolvedResultToScenario(md,rec,sid,*run.input,*run.result);
        emit MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false,sid);
        dlg.done(2);
    });
    QObject::connect(close,&QPushButton::clicked,&dlg,&QDialog::reject);
    if(!runs.empty())table->selectRow(0);
    choose();
    int response=dlg.exec();
    auto* hub=MotionPanelHub::instance();
    if(response==2){
        int sid=runs[table->currentRow()].result->scenarioId;
        showTrialMonitor(parent,sid);seekTrialFrame(sid,frame->value()-1);
    } else if(response==3 || response==5) {
        if(response==5)source="scenarios";
        emit MotionWorkbenchSignals::instance()->selectEntityInTreeRequestedSig(source,object);
        hub->openEntityByCollection(source,object);
    } else if(response==4)hub->importMotionResultInteractive();
}
} // namespace MxMotionExt
