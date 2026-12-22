#pragma once
#include "MotionXiaoMaiController.h"
#include "TrialDesktopActions.h"
#include <memory>
#include "MotionModelStore.h"
#include "NativeMotionSolver.h"
#include <functional>
#include "mTreeModel.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QPushButton>
#include <QTextBrowser>
#include <QThread>
#include <QTreeView>
#include <QDir>

namespace MxMotionExt::Trial {
// 仅在隔离桌面的回归入口运行，使用本地快捷操作，不提交网络会话。
inline bool verifyAssistantActions(QWidget* main, int modelId, MotionModelRecord& rec,
                                   int original, const QDir& out, QString& detail) {
    auto pump = [](int ms) {
        QElapsedTimer clock;
        clock.start();
        do { QApplication::processEvents(QEventLoop::AllEvents,20); QThread::msleep(3); }
        while(clock.elapsed()<ms);
    };
    std::unique_ptr<DesktopActions> mouse;
    if(qEnvironmentVariableIntValue("MX_TRIAL_CAPTURE")==1)
        mouse=std::make_unique<DesktopActions>(main,out,"01-assistant",detail);
    auto* controller = MotionXiaoMaiController::instance();
    controller->showAndOpenChat();
    pump(250);
    auto* assistant = controller->assistant();
    auto* chat = assistant ? assistant->chatWindow() : nullptr;
    if(!chat || !chat->isVisible()) {detail+=" 未打开小迈";return false;}
    if(mouse){
        assistant->setProperty("mxTrialAssistant",true);
        chat->setProperty("mxTrialAssistant",true);
        mouse->settle(900);
    }
    auto snapshot=[&](const QString& key) {
        pump(120);
        if(mouse){
            mouse->settle(key=="commands"?710:2760);
            if(!mouse->save(key))return false;
        }
        return chat->grab().save(out.filePath("assistant-"+key+".png"));
    };
    auto invoke=[&](const QString& label) {
        if(auto* more=chat->findChild<QPushButton*>("XiaoMaiQuickToggle"))
            if(more->isVisible() && !more->isChecked()) {
                if(mouse){if(!mouse->tap(more))return false;mouse->settle(740);}
                else more->click();
                pump(120);
            }
        for(auto* button:chat->findChildren<QPushButton*>("XiaoMaiChip")) {
            if(button->isVisible() && button->isEnabled() && button->text()==label){
                if(mouse){if(!mouse->tap(button))return false;}
                else button->click();
                pump(135);
                return true;
            }
        }
        return false;
    };
    auto response=[&]{
        const auto messages=chat->findChildren<QTextBrowser*>("XiaoMaiAssistantBubble");
        return messages.isEmpty()?QString():messages.last()->toPlainText();
    };
    auto fail=[&](const QString& reason){
        detail+=" "+reason+" "+response().left(165);
        snapshot("check");
        return false;
    };
    auto found=rec.solvedResults.find(original);
    if(found==rec.solvedResults.end() || !found->second)return fail("缺少基准结果");
    const auto baseline=found->second;
    const auto baselineRun=baseline->runId;
    const auto ids=rec.scenarios.getAllIDs();
    detail+=QString(" 模型 %1，方案 %2，原方案 %3。").arg(modelId).arg(ids.size()).arg(original);
    if(!snapshot("commands"))return false;
    if(ids.size()==1) {
        if(!invoke("结果解读") || !response().contains(QString("方案 #%1").arg(original))
            || !response().contains("RMS"))return fail("单方案解读失败");
        if(response().contains("_Mag") || !response().contains("AB 长度") || !response().contains("AC 载荷"))
            return fail("测量或载荷未出现在摘要中");
        if(!snapshot("summary") || !invoke("曲线极值") || !response().contains("最小值")
           || !response().contains("最大值") || !response().contains("200"))return fail("曲线极值不完整");
        return snapshot("extrema");
    }
    if(ids.size()!=2)return fail("需要有两个独立方案");
    const int next=ids.front()==original?ids.back():ids.front();
    detail+=QString(" 单独求解 %1。").arg(next);
    if(rec.solvedResults.count(next))return fail("新方案已有求解结果");
    auto choose=[&](int id, bool append=false){
        QModelIndex chosen;
        QTreeView* selected=nullptr;
        for(auto* tree:main->findChildren<QTreeView*>()) {
            if(!tree->property("mechPreTreeView").toBool() || !tree->model() || !tree->selectionModel())continue;
            if(!append)tree->selectionModel()->clearSelection();
            if(id<0 || selected)continue;
            auto* model=tree->model();
            std::function<void(QModelIndex)> search=[&](QModelIndex parent){
                for(int i=0;i<model->rowCount(parent) && !selected;++i){
                    const auto idx=model->index(i,0,parent);
                    if(idx.data(MechPreData::Roles::TypeRole).toInt()==MxFunctions::Motion_ScenarioChildItem &&
                       idx.data(MechPreData::Roles::ModelRole).toInt()==modelId &&
                       idx.data(MechPreData::Roles::PhyidRole).toInt()==id){
                        selected=tree;chosen=idx;return;
                    }
                    if(idx.isValid() && model->hasChildren(idx))search(idx);
                }
            };
            search({});
        }
        if(selected && chosen.isValid())selected->selectionModel()->select(chosen,QItemSelectionModel::Select|QItemSelectionModel::Rows);
        pump(80);
        return id<0 || selected;
    };
    if(!choose(-1) || !invoke("开始求解") || !response().contains("选中一个方案"))return fail("空选区应提示选择");
    if(!choose(original) || !choose(next,true) || !invoke("开始求解") || !response().contains("多个方案"))return fail("多选应提示选择");
    if(!choose(next) || !invoke("结果解读") || !response().contains("尚无结果") || rec.solvedResults.count(next))
        return fail("未求解时不应沿用其他方案");
    if(!snapshot("scope") || !invoke("开始求解"))return fail("未能启动当前方案");
    QElapsedTimer wait;
    wait.start();
    while(wait.elapsed()<25000 && !rec.solvedResults.count(next))pump(40);
    pump(320);
    if(!snapshot("solved") || !rec.solvedResults.count(next) || !rec.solvedResults.at(next) ||
       rec.solvedResults.at(next)->frames.empty() || !rec.solvedResults.count(original) ||
       rec.solvedResults.at(original)!=baseline || baseline->runId!=baselineRun)
        return fail("目标结果缺失或其他方案被改写");
    if(!choose(next) || !invoke("结果解读") || !response().contains(QString("方案 #%1").arg(next))
        || !response().contains("RMS"))return fail("目标方案解读失败");
    detail+=QString(" 基准 %1 帧，目标 %2 帧，基准结果标识未变。")
        .arg(baseline->frames.size()).arg(rec.solvedResults.at(next)->frames.size());
    return snapshot("summary");
}
} // namespace MxMotionExt::Trial
