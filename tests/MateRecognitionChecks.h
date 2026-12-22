#pragma once
#include "AssemblyInteractionChecks.h"
#include "GeometryWorkbench/MxMateRecognition.h"
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QToolButton>

namespace MxRecognitionChecks {
template<typename Check>
void run(MxUi::MxMainWindow& w, const QDir& out, Check test) {
    using namespace MxUi::MateRecognition;
    using namespace MxInputChecks;
    auto& doc=w.assemblyDocument();
    auto* wb=w.motionWorkbench();
    auto* cmd=w.findChild<QToolButton*>("mxAssemblyRecognizeMates");
    test("独立识别入口",cmd!=nullptr);
    if(!cmd)return;

    // 仅从环境获取几何文件，无工程或运行数据。大型输入只核对统计及求解，不导出几何或截图。
    QString error;
    const auto small=qEnvironmentVariable("MX_RECOGNIZE_STEP");
    const auto large=qEnvironmentVariable("MX_RECOGNIZE_LARGE");
    auto load=[&](const QString& file,int expected) {
        const bool opened=w.openProjectOrCadFile(file);
        pumpUi(80);
        const auto count=doc.totalLeafInstanceCount();
        test(QString("纯几何导入 %1 个实例").arg(expected),opened && count==expected &&
            doc.assemblyMates().empty() && wb->motionDocument().collection("joints").isEmpty(),
            QString("实例 %1，配合 %2，运动副 %3").arg(count).arg(doc.assemblyMates().size()).arg(wb->motionDocument().collection("joints").size()));
        return opened && count==expected;
    };
    if(!large.isEmpty() && load(large,171)) {
        int transformed=0;
        for(const auto& n:doc.nodes())if(!n.isSubAssembly && !n.worldTransform.isIdentity())++transformed;
        const auto before=doc.capturePositions();
        const auto result=candidates(doc,1.);
        int axis=0,touch=0,dist=0,centered=0,tangency=0,verified=0;
        Connections links(doc);
        std::vector<Mate> chosen;
        for(const auto& c:result) {
            const auto& m=c.mate;
            axis+=m.kind==Kind::Concentric;
            touch+=m.kind==Kind::TouchAlign;
            dist+=m.kind==Kind::DistanceOffset;
            if(!m.advanced() && links.join(m))chosen.push_back(m);
            if(m.kind==Kind::Width || m.kind==Kind::Tangent){
                centered+=m.kind==Kind::Width;tangency+=m.kind==Kind::Tangent;
                if(commit(doc,{m},error) && doc.assemblyMates().back().maxError<1.e-4 &&
                   std::all_of(doc.nodes().begin(),doc.nodes().end(),[&](const auto& n){
                       const auto i=before.localPoses.find(n.nodeId);
                       if(i==before.localPoses.end())return true;
                       for(int r=0;r<3;++r)for(int c=0;c<4;++c)
                           if(std::abs(i->second(r,c)-n.localTransform(r,c))>1.e-4)return false;
                       return true;
                   }))++verified;
                doc.restorePositions(before);
            }
        }
        test("大型装配高级候选逐项复算",centered>0 && tangency>0 && verified==centered+tangency,
            QString("居中 %1，相切 %2，逐项复算 %3 ").arg(centered).arg(tangency).arg(verified)+error);
        test("有变换的装配和多实例扫描",transformed>0 && axis>0 && touch>0 && dist>0 &&
             before.localPoses==doc.capturePositions().localPoses && doc.assemblyMates().empty(),
             QString("非单位变换 %1，同轴 %2，贴合 %3，距离 %4").arg(transformed).arg(axis).arg(touch).arg(dist));
        test("大型装配无闭环批次",commit(doc,chosen,error) && doc.assemblyMates().size()==chosen.size() &&
             std::all_of(doc.assemblyMates().begin(),doc.assemblyMates().end(),[](auto& m){return m.satisfied && m.maxError<1.e-4;}),
             QString::number(chosen.size()));
        doc.restorePositions(before);
    }
    if(!small.isEmpty() && load(small,6)) {
        bool names=true;
        for(const auto& n:doc.nodes())names=names && !n.name.contains("STEP translator");
        test("默认名称简化",names);
        auto original=doc.capturePositions();
        auto* viewport=w.primaryViewport();
        if(viewport) {
            const auto b=doc.computeSceneWorldBounds();
            viewport->camera().setStandardView(MxRender::StandardView::IsometricZUp,&b);
            MxRender::MxBgfxContext::instance().requestFrame();
            pumpUi(100);
        }
        auto review=[&](bool save) {
            QTimer timer;
            bool seen=false;
            QObject::connect(&timer,&QTimer::timeout,&w,[&] {
                auto* dialog=w.findChild<QDialog*>("mxMateRecognition");
                if(!dialog || !dialog->isVisible())return;
                timer.stop();
                seen=true;
                auto* grid=dialog->findChild<QTableWidget*>("mxRecognizedPairs");
                auto* buttons=dialog->findChild<QDialogButtonBox*>();
                auto* filter=dialog->findChild<QComboBox*>("mxRecognizeType");
                auto* range=dialog->findChild<QComboBox*>("mxRecognizeScope");
                auto* gap=dialog->findChild<QDoubleSpinBox*>("mxRecognizeGap");
                if(!buttons || !grid || !filter || !range || !gap || grid->rowCount()!=9) {
                    test("识别候选和筛选控件",false,QString::number(grid?grid->rowCount():-1));
                    dialog->reject();
                    return;
                }
                auto count=[&] {int c=0;for(int i=0;i<grid->rowCount();++i)c+=!grid->isRowHidden(i);return c;};
                auto* ok=buttons->button(QDialogButtonBox::Ok);
                test("候选默认不勾选",!ok->isEnabled() && count()==9 && doc.assemblyMates().empty());
                if(!save) {
                    filter->setCurrentIndex(filter->findData(int(Kind::DistanceOffset)));
                    const bool one=count()==1;
                    gap->setValue(0.);
                    QMetaObject::invokeMethod(gap,"editingFinished",Qt::DirectConnection);
                    test("1 mm 对向面间隙，零阈值不识别为贴合",one && count()==0 && !ok->isEnabled());
                    filter->setCurrentIndex(filter->findData(int(Kind::Width)));
                    test("居中候选与距离阈值无关",count()==1);
                    filter->setCurrentIndex(filter->findData(int(Kind::Concentric)));
                    range->setCurrentIndex(1);
                    const bool group=count()==7;
                    range->setCurrentIndex(2);
                    test("子装配、零件范围过滤",group && count()>0 && count()<7);
                    range->setCurrentIndex(0);
                    filter->setCurrentIndex(0);
                    grid->setCurrentCell(2,1);
                    const auto& marks=w.sceneSelection().tempTopoHighlights;
                    test("两面预览且不提交",marks.size()==2 &&
                         marks[0].hit.instanceNodeId!=marks[1].hit.instanceNodeId &&
                         doc.assemblyMates().empty() && doc.capturePositions().localPoses==original.localPoses);
                    buttons->button(QDialogButtonBox::Cancel)->click();
                    return;
                }
                grid->setCurrentCell(1,1);
                grid->item(1,0)->setCheckState(Qt::Checked);
                test("同一对零件不重复添加",ok->isEnabled() &&
                     !grid->item(7,0)->flags().testFlag(Qt::ItemIsUserCheckable));
                pumpUi(180);
                dialog->grab().save(out.filePath("recognition.png"));
                if(viewport)viewport->grabFramebufferImage().save(out.filePath("support.png"));
                if(ok->isEnabled())ok->click();
                if(dialog->isVisible())dialog->reject();
            });
            timer.start(50);
            cmd->click();
            timer.stop();
            test("进入识别窗口",seen);
        };
        review(false);
        test("取消恢复高亮和位置",doc.assemblyMates().empty() && w.sceneSelection().tempTopoHighlights.empty() &&
            doc.capturePositions().localPoses==original.localPoses);
        review(true);
        test("确认只创建一项",doc.assemblyMates().size()==1 && w.sceneSelection().tempTopoHighlights.empty());
        if(doc.assemblyMates().size()==1) {
            const auto m=doc.assemblyMates().front();
            const auto fresh=candidates(doc,1.);
            test("重复识别排除已有配合",std::count_if(fresh.begin(),fresh.end(),[](const auto& c){return !c.mate.advanced();})==6 && !commit(doc,{m},error));
            w.undoStack().undo();
            const bool undone=doc.assemblyMates().empty() && doc.capturePositions().localPoses==original.localPoses;
            w.undoStack().redo();
            test("整体撤销和重做",undone && doc.assemblyMates().size()==1);
            auto* edit=MxUi::openEditAssemblyMatePanel(&w,m.mateId);
            test("已有配合可编辑",edit && edit->template findChild<QCheckBox*>("mate_axial"));
            w.unEditInfoWindow();
            QTemporaryDir tmp;
            const auto saved=tmp.filePath("recognized.zip");
            const bool reload=tmp.isValid() && wb->exportMotionModelFile(saved,&error) && wb->importMotionModelFile(saved,&error);
            const auto* restored=doc.assemblyMate(m.mateId);
            test("保存重开支撑面与类型",reload && restored && restored->satisfied && restored->kind==m.kind &&
                restored->movingSubIndex==m.movingSubIndex && restored->referenceSubIndex==m.referenceSubIndex,error);
        }
    }
    Document model;
    model.resetToEmptyAssembly("接触面");
    test("空装配",candidates(model,1.).empty());
    auto box=BRepPrimAPI_MakeBox(10.,10.,10.).Shape();
    QMatrix4x4 at;
    auto a=model.addCustomShapePart(0,"左",box,at,QColor(Qt::gray));
    at.translate(10,0,0);
    auto b=model.addCustomShapePart(0,"右",box,at,QColor(Qt::blue));
    Mate fixed;
    fixed.kind=Kind::FixComponent;
    fixed.movingNodeId=b;
    model.addAssemblyMate(fixed,error);
    auto pair=candidates(model,0.);
    test("贴合方向，固定件仅作参考",pair.size()==1 && pair.front().mate.kind==Kind::TouchAlign &&
         pair.front().mate.referenceNodeId==b && pair.front().mate.movingNodeId==a);
    if(!pair.empty()) {
        const auto draft=pair.front().mate;
        test("重复及闭环不提交",!commit(model,{draft,draft},error) && model.assemblyMates().size()==1);
        at.translate(20,0,0);
        const auto third=model.addCustomShapePart(0,"远端",box,at,QColor(Qt::gray));
        auto invalid=draft;
        invalid.movingNodeId=third;
        invalid.referenceDatumId=999999u;
        const auto state=model.capturePositions();
        test("批次失败恢复原有配合和位置",!commit(model,{draft,invalid},error) &&
             model.assemblyMates().size()==1 && state.localPoses==model.capturePositions().localPoses);
        test("端面贴合求解",commit(model,{draft},error) && model.assemblyMates().size()==2);
    }
    fixed.movingNodeId=a;
    model.addAssemblyMate(fixed,error);
    const auto remaining=candidates(model,0.);
    test("两端固定不再推荐",std::none_of(remaining.begin(),remaining.end(),[&](const auto& c){
        return c.mate.movingNodeId==a || c.mate.movingNodeId==b;
    }));
}
}

