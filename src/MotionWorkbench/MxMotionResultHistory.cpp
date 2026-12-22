#include "MxMotionPanelHelpers.h"
#include "NativeInitialPose.h"
#include "mFramelessDialog.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace MxMotionUi {
using namespace MotionOcc;

void MxMotionWorkbench::retainPreviousRun(int sid,const QString& replacingId) {
    auto r=m_resultsByScenario.find(sid);
    auto input=m_inputsByScenario.find(sid);
    if(r==m_resultsByScenario.end() || input==m_inputsByScenario.end()) return;
    if(!replacingId.isEmpty()) m_pastRuns.erase(std::remove_if(m_pastRuns.begin(),m_pastRuns.end(),
        [&](const SavedRun& h){return h.result.runId==replacingId;}),m_pastRuns.end());
    if(r->second.frames.empty() || r->second.runId==replacingId) return;
    m_pastRuns.push_back({std::move(r->second),std::move(input->second),m_resultSources.value(sid)});
}

bool MxMotionWorkbench::activateResultRun(const QString& id) {
    if(id.isEmpty()) return false;
    for(const auto& entry:m_resultsByScenario)
        if(entry.second.runId==id) return activateScenarioResult(entry.first);
    const auto it=std::find_if(m_pastRuns.begin(),m_pastRuns.end(),[&](const SavedRun& saved){return saved.result.runId==id;});
    if(it==m_pastRuns.end()) return false;
    const int sid=it->result.scenarioId;
    std::swap(it->result,m_resultsByScenario[sid]);
    std::swap(it->input,m_inputsByScenario[sid]);
    std::swap(it->fingerprint,m_resultSources[sid]);
    if(it->result.frames.empty()) m_pastRuns.erase(it);
    const bool ok=activateScenarioResult(sid);
    if(ok && m_host.requestTreeRefresh) m_host.requestTreeRefresh();
    return ok;
}

int MxMotionWorkbench::createScenarioFromFrame(int index,bool velocities,bool repeatActions,QString* error) {
    QString issue;
    if(!m_hasSolvedResult) issue="请先选择并查看一组有效结果。";
    else if(m_resultIsHistorical) issue="模型与该次运行的输入不一致，请先恢复原模型或重新求解。";
    QJsonObject sc;
    if(!issue.isEmpty() || !scenarioFromFrame(m_motionDoc,m_lastResult,index,velocities,repeatActions,sc,issue)) {
        if(error) *error=issue;
        return -1;
    }
    auto next=m_motionDoc;
    const int id=MxMotionCore::MxNextMotionBridge::allocateEntityId(next,"scenarios");
    sc["id"]=id;
    sc["name"]=sc.value("name").toString()+QString("  #%1").arg(id);
    MxMotionCore::MxNextMotionBridge::upsertEntity(next,"scenarios",sc);
    commitMotionDocument(std::move(next),QString("从第 %1 帧新建工况").arg(index+1));
    if(error) error->clear();
    return id;
}

void MxMotionWorkbench::openResultHistory() {
    MechMainWindow::mFramelessDialog dialog(m_host.mainWindow);
    dialog.setWindowTitle("求解记录");
    dialog.setObjectName("mxResultHistory");
    dialog.resize(920,586);
    auto* root=new QVBoxLayout;
    const int pad=MxFunctions::UiMetrics::windowInset();
    root->setContentsMargins(pad,pad,pad,pad);
    root->setSpacing(MxFunctions::UiMetrics::rowGap());
    auto* table=new QTableWidget(0,6);
    table->setObjectName("mxResultHistoryTable");
    table->setHorizontalHeaderLabels({"方案","运行编号","结果","终止原因","有效帧","截止时刻 (s)"});
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(26);
    table->setAlternatingRowColors(true);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    int selected=-1;
    QVector<std::pair<const RigidResult*,const NativeMotionInput*>> runs;
    auto add=[&](const RigidResult& r,const NativeMotionInput& input){
        if(r.frames.empty()) return;
        auto sc=input.document.entity("scenarios",r.scenarioId);
        const int i=table->rowCount();
        runs.append({&r,&input});
        if(m_hasSolvedResult && r.runId==m_lastResult.runId) selected=i;
        QString name=sc.value("name").toString(QString("方案 %1").arg(r.scenarioId));
        const QString state=r.complete()?"完整":r.frames.size()==1?"仅初态":r.termination==ResultTermination::Unspecified?"未标记":"部分";
        const QStringList cells{(i==selected?"当前 · ":"")+name,r.runId.left(8),state,
            terminationText(r.termination),QString::number(r.frames.size()),QString::number(r.frames.back().seconds,'g',12)};
        table->insertRow(i);
        for(int col=0;col<cells.size();++col) {
            auto* cell=new QTableWidgetItem(cells[col]);
            cell->setToolTip(col==1?r.runId:cells[col]);
            table->setItem(i,col,cell);
        }
    };
    for(auto it=m_resultsByScenario.rbegin();it!=m_resultsByScenario.rend();++it)
        if(m_inputsByScenario.count(it->first)) add(it->second,m_inputsByScenario.at(it->first));
    for(auto it=m_pastRuns.rbegin();it!=m_pastRuns.rend();++it) add(it->result,it->input);
    root->addWidget(table,3);
    auto* details=new QPlainTextEdit;
    details->setObjectName("mxRunDetails");
    details->setReadOnly(true);
    details->setPlaceholderText("完成一次求解后，这里会显示输入、动作记录和终止原因。");
    root->addWidget(details,2);
    auto* options=new QHBoxLayout;
    auto* frame=new QSpinBox;
    frame->setObjectName("mxRunFrame");
    auto* stamp=new QLabel;
    auto* velocity=new QCheckBox("继承刚体速度");
    velocity->setChecked(true);
    auto* repeat=new QCheckBox("重新执行动作时序");
    auto* create=new QPushButton("由此帧新建工况");
    create->setObjectName("mxCreatePoseScenario");
    options->addWidget(new QLabel("有效帧"));options->addWidget(frame);options->addWidget(stamp);
    options->addStretch();options->addWidget(velocity);options->addWidget(repeat);options->addWidget(create);
    root->addLayout(options);
    auto* note=new QLabel;
    note->setWordWrap(true);
    note->setMinimumHeight(note->fontMetrics().lineSpacing()+4);
    root->addWidget(note);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Close);
    auto* view=buttons->addButton("查看所选帧",QDialogButtonBox::ActionRole);
    view->setObjectName("mxViewRun");
    auto* locate=buttons->addButton("定位中止对象",QDialogButtonBox::ActionRole);
    locate->setObjectName("mxLocateRunFailure");
    auto* save=buttons->addButton("另存归档…",QDialogButtonBox::ActionRole);
    save->setToolTip("关闭或切换工程前，可将需要保留的结果另存为归档。");
    view->setToolTip("查看所选帧后可另存归档或创建新工况。");
    create->setToolTip("新工况从零时刻开始，位置驱动从所选坐标起算，速度按约束校正。接触、机电液、控制器、历史变量和动作状态重新初始化。");
    buttons->button(QDialogButtonBox::Close)->setText("关闭");
    root->addWidget(buttons);
    dialog.setExternalLayout(root);
    auto current=[&]() -> const RigidResult* {
        const int i=table->currentRow();
        return i>=0 && i<runs.size()?runs.at(i).first:nullptr;
    };
    auto faultTarget=[&]() -> QPair<QString,int> {
        const auto* r=current();
        if (!r || r->complete()) return {{},-1};
        const QStringList allowed{"sensors","joints","drives","springs","scalarForces","vectorForces",
                                      "threePointForces","scalarTorques","threePointTorques","autoFlexBodies","importedMnfBodies"};
        for(int i=r->events.size()-1;i>=0;--i) {
            auto e=r->events.at(i).toObject();
            const bool timeout=e.value("event")=="超时";
            auto type=timeout?QStringLiteral("drives"):e.value("sourceType").toString();
            int id=e.value(timeout?"driveId":"sourceId").toInt(-1);
            if (id>=0 && allowed.contains(type) && !m_motionDoc.entity(type,id).isEmpty()) return {type,id};
        }
        return {{},-1};
    };
    auto timeLabel=[&](){
        const auto* r=current();
        if(r && frame->value()>0 && frame->value()<=int(r->frames.size()))
            stamp->setText(QString("%1 s").arg(r->frames.at(frame->value()-1).seconds,0,'g',10));
    };
    connect(frame,qOverload<int>(&QSpinBox::valueChanged),&dialog,timeLabel);
    auto sync=[&](){
        const auto* r=current();
        const bool active=table->currentRow()==selected && r;
        view->setEnabled(r);frame->setEnabled(r);
        save->setEnabled(active);create->setEnabled(active && !m_resultIsHistorical);
        const auto bad=faultTarget();
        locate->setEnabled(active && !m_resultIsHistorical && bad.second>=0);
        locate->setToolTip(locate->isEnabled()?QString("打开%1并显示相关对象").arg(m_motionDoc.entity(bad.first,bad.second).value("name").toString())
              :QString("查看与当前模型一致的中止记录后，如有明确的关联对象，即可定位。"));
        velocity->setEnabled(create->isEnabled());
        repeat->setEnabled(false);
        if(!r) return;
        const auto& in=*runs.at(table->currentRow()).second;
        const auto sc=in.document.entity("scenarios",r->scenarioId);
        repeat->setEnabled(create->isEnabled() && !sc.value("actionSequence").toArray().isEmpty());
        repeat->setChecked(false);
        frame->setRange(1,int(r->frames.size()));
        frame->setValue(active?currentAnimationFrameIndex()+1:1);
        timeLabel();
        QStringList lines;
        lines<<QString("运行 %1    ·    %2    ·    终时 %3 s    ·    输出间隔 %4 s")
            .arg(r->runId).arg(in.document.entity("scenarios",r->scenarioId)["name"].toString("求解方案")).arg(in.scenario.duration,0,'g',10).arg(in.scenario.step,0,'g',10);
        lines<<QString("运动体 %1    ·    运动副 %2    ·    驱动 %3    ·    测量 %4    ·    结果通道 %5")
            .arg(in.document.collection("bodies").size()).arg(in.document.collection("joints").size())
            .arg(in.document.collection("drives").size()).arg(in.document.collection("sensors").size()).arg(r->channels.size());
        if(!r->complete() && r->attemptedTime>=0) lines<<QString("未完成的目标时刻 %1 s").arg(r->attemptedTime,0,'g',12);
        for(const auto& ev:r->events) {
            auto e=ev.toObject();
            QString measured;
            if(e.contains("measured")) measured=QString("测量 %1 / 阈值 %2 %3").arg(e.value("measured").toDouble(),0,'g',8)
                .arg(e.value("threshold").toDouble(),0,'g',8).arg(e.value("measurementUnit").toString());
            lines<<QString("%1 s    %2    %3    %4").arg(e.value("time").toDouble(),0,'g',10).arg(e.value("name").toString(),
                      e.value("event").toString(),measured);
        }
        lines.append(r->diagnostics);
        details->setPlainText(lines.join('\n'));
        if(!active) note->setText("尚未载入所选记录");
        else if(m_resultIsHistorical) note->setText("当前模型输入与所选记录不一致，可回看和归档。恢复原模型后才可复用姿态。");
        else note->setText("新工况将重置时钟及接触、机电液、控制和动作状态。");
    };
    connect(table,&QTableWidget::currentCellChanged,&dialog,sync);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QString run;
    int target=-1,newCase=-1;
    auto show=[&](){
        if(!current()) return;
        run=current()->runId;
        target=frame->value()-1;
        dialog.accept();
    };
    QPair<QString,int> fault{QString(),-1};
    connect(locate,&QPushButton::clicked,&dialog,[&] {
        fault=faultTarget();
        if(fault.second>=0) dialog.accept();
    });
    connect(view,&QPushButton::clicked,&dialog,show);
    connect(table,&QTableWidget::cellDoubleClicked,&dialog,show);
    connect(create,&QPushButton::clicked,&dialog,[&]{
        QString err;
        newCase=createScenarioFromFrame(frame->value()-1,velocity->isChecked(),repeat->isChecked(),&err);
        if(newCase<0) {note->setText(err);return;}
        dialog.accept();
    });
    connect(save,&QPushButton::clicked,&dialog,[&]{
        const auto file=QFileDialog::getSaveFileName(&dialog,"另存运行结果","运行_"+current()->runId.left(8)+".mxmres","运动结果 (*.mxmres)");
        if(file.isEmpty()) return;
        QString error;
        if(exportMotionResultArchive(file,current()->scenarioId,&error)) note->setText("已保存至 "+file);
        else note->setText(error);
    });
    if(!runs.isEmpty()) table->setCurrentCell(std::max(0,selected),0);
    sync();
    if(dialog.exec()!=QDialog::Accepted) return;
    if(fault.second>=0) {
        setAnimationPlaying(false);
        enterPreProcessingViewportMode();
        openEntityEditorPanel(fault.first,fault.second);
        const auto name=m_motionDoc.entity(fault.first,fault.second).value("name").toString();
        if (m_host.setStatusBanner) m_host.setStatusBanner("已定位到 "+name+"。修改输入后请重新求解。");
        return;
    }
    if(newCase>=0) {
        m_activeScenarioId=newCase;
        m_hasSolvedResult=false;
        m_postPlaybackViewActive=false;
        if(m_plotWidget) m_plotWidget->clearPlot();
        refreshMeasurementMonitor();
        enterPreProcessingViewportMode();
        openEntityEditorPanel("scenarios",newCase);
        if(m_host.setStatusBanner) m_host.setStatusBanner("已新建工况。请检查新方案的驱动与时序后求解，原运行仍可在求解记录中查看。");
    } else if(target>=0 && activateResultRun(run)) {
        seekAnimationFrame(target);
        showMeasurementMonitor();
    }
}
} // namespace MxMotionUi
