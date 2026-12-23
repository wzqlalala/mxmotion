#include "TrialPanels.h"
#include "NativeMotionGeometry.h"
#include "NativeFlexExchange.h"
#include "NativePhysicalInput.h"
#include "NativeMnfSelection.h"
#include "MotionModeInspectorDialog.h"
#include "NativeFlexSettings.h"
#include "NativeFlexInterfaces.h"
#include "NativeMotionLoadExport.h"
#include "MxFlexStressRecovery.h"
#include <QTextStream>

namespace MxMotionExt::Trial {
bool editFlexInterfaces(QWidget*,Model*,const NativeMotionDocument&,QJsonObject&);

void flexPanel(Context& ctx) {
    using namespace MxMotionCore;
    Form f(ctx.parent,"柔性接口与应力","mxTrialFlex",710,604);
    auto* body=new QComboBox;
    QMap<int,QString> names;
    for(const QString kind:{"autoFlexBodies","importedMnfBodies"})for(const auto& v:ctx.doc.collection(kind)){
        auto o=v.toObject();
        names.insert(body->count(),MxMateJoints::cleanLabel(o["name"].toString(),"柔性体"));
        body->addItem(QString(),o["id"].toInt());
        body->setItemData(body->count()-1,kind,Qt::UserRole+1);
    }
    names=MxMateJoints::distinctLabels(names);
    for(int i=0;i<body->count();++i)body->setItemText(i,names.value(i));
    if(!body->count()){ctx.warn("请先定义自动柔性体或导入模态中性文件。");return;}
    auto* damping=new QComboBox;damping->addItems({"无阻尼","模态阻尼","瑞利阻尼","默认分频段"});
    auto* ratio=number(.02);auto* mass=number(0);auto* stiff=number(0);auto* cutoff=number(0);
    auto* modes=integer(4,1,2000);
    auto* material=new QLabel;material->setWordWrap(true);
    auto* ports=new QPushButton("检查接口分组…");
    auto* inspect=new QPushButton("检查频率与阻尼");
    inspect->setToolTip("按当前输入检查频率与阻尼。请对照最高保留频率和激励频带，增加阶数后复核响应收敛性。");
    auto* deck=new QPushButton("导出计算文件…");
    deck->setToolTip("按当前材料与实际节点组导出固定接口模态计算文件（BDF、INP）。");
    auto* modalCsv=new QPushButton("导出频率与振型…");modalCsv->setObjectName("mxExportModalCsv");
    modalCsv->setEnabled(false);
    RigidFlexResult modal;
    auto* reduction=new QComboBox;reduction->setObjectName("mxFlexReductionMethod");
    reduction->addItem("自动选择","");
    reduction->addItem("内存模态缩减","InMemory");
    reduction->addItem("生成模态中性文件","ExternalMnf");
    reduction->setToolTip("独立接口中的多副共点默认按接口体做内存缩减。其余独立接口沿用模态中性文件缩减。");
    auto* values=new QTableWidget(0,3);
    values->setHorizontalHeaderLabels({"阶次","频率 (Hz)","阻尼比"});
    values->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    values->setEditTriggers(QAbstractItemView::NoEditTriggers);
    values->setMaximumHeight(160);
    auto* field=new QComboBox;
    for(const auto& q:allFlexQuantities())field->addItem(q.displayName+" ("+q.unit+")",int(q.quantity));
    field->setCurrentIndex(field->findData(int(FlexDynamicQuantity::VonMisesStress)));
    auto* scan=new QPushButton("计算逐节点包络");
    scan->setToolTip("使用已求解记录查找每个节点的峰值。各节点峰值可能出现在不同帧。");
    auto* jump=new QPushButton("定位峰值帧");
    auto* out=new QPushButton("导出包络");
    auto* loadout=new QPushButton("导出峰值帧载荷");
    auto* joint=choices(ctx.doc,"joints");
    auto* apply=f.button("确定");
    f.fields->addRow("柔性体",body);f.fields->addRow("接口与材料",material);
    f.fields->addRow("保留阶数",row({modes,new QLabel("截止频率 (Hz)"),cutoff,ports}));
    f.fields->addRow("阻尼",row({damping,new QLabel("模态阻尼比"),ratio}));
    f.fields->addRow("质量项 α (s⁻¹)",row({mass,new QLabel("刚度项 β (s)"),stiff}));
    f.fields->addRow("独立接口缩减",reduction);
    f.fields->addRow("模态检查",row({inspect,deck,modalCsv}));
    f.fields->addRow(values);
    f.fields->addRow("求解结果",row({field,scan}));
    f.fields->addRow("全时程峰值",row({jump,out}));
    f.fields->addRow("运动副作用端",row({joint,loadout}));
    QJsonObject draft;QString group,error;
    bool imported=false;
    auto run=ctx.rec.solvedResults.find(ctx.scenario);
    if(run==ctx.rec.solvedResults.end() && ctx.rec.solvedResults.size()==1)run=ctx.rec.solvedResults.begin();
    auto res=run==ctx.rec.solvedResults.end()?nullptr:run->second;
    auto source=res?ctx.rec.solvedInputs.find(run->first):ctx.rec.solvedInputs.end();
    auto snapshot=source==ctx.rec.solvedInputs.end()?nullptr:source->second;
    FlexFieldEnvelope envelope;VirtualStrainGaugeReport peak;
    int scope=-1;
    auto reset=[&]{
        jump->setEnabled(false);out->setEnabled(false);loadout->setEnabled(false);
        scan->setEnabled(res && snapshot && !res->flexBodies.empty());
    };
    auto showDamping=[&]{
        ratio->setEnabled(damping->currentIndex()==1);
        mass->setEnabled(damping->currentIndex()==2);stiff->setEnabled(damping->currentIndex()==2);
    };
    auto select=[&]{
        group=body->currentData(Qt::UserRole+1).toString();imported=group=="importedMnfBodies";
        draft=ctx.doc.entity(group,body->currentData().toInt());
        auto s=NativeFlexSettings::read(draft,imported);
        if(imported && damping->count()==3)damping->addItem("默认分频段");
        if(!imported && damping->count()==4)damping->removeItem(3);
        damping->setCurrentIndex(s.dampingType<0?3:s.dampingType);
        mass->setText(QString::number(s.mass,'g',12));stiff->setText(QString::number(s.stiffness,'g',12));
        cutoff->setText(QString::number(s.cutoff,'g',12));ratio->setText(QString::number(s.ratio,'g',12));
        const auto selected=draft["sourceModeIds"].toArray();
        modes->setMaximum(imported?4096:2000);
        modes->setValue(imported && !selected.isEmpty()?selected.size():draft["modeCount"].toInt(10));values->setRowCount(0);
        for(auto* b:{deck,ports})b->setEnabled(!imported);
        reduction->setEnabled(!imported && draft.value("interfaceMode")=="Independent");
        reduction->setCurrentIndex(std::max(0,reduction->findData(draft.value("reductionMethod").toString())));
        modalCsv->setEnabled(false);
        modes->setEnabled(!imported);cutoff->setEnabled(!imported);
        const auto m=draft["material"].toObject();
        QString portsText="共享接口";
        if(!imported && draft.value("interfaceMode")=="Independent") {
            const auto plan=planFlexInterfaces(ctx.doc,draft);
            const int groups=plan.ports.isEmpty()?plan.attachments.size():plan.ports.size();
            const bool manual=!draft.value("interfaceJointGroups").toArray().isEmpty() || !draft.value("attachGroups").toArray().isEmpty();
            portsText=!plan.error.isEmpty()?"接口分组待检查":
                QString("%1 · %2 个运动副，%3 组接口").arg(manual?"指定分组":"自动识别").arg(plan.attachments.size()).arg(groups);
        }
        material->setText(imported?"导入的模态基和接口":QString("%1 · 弹性模量 %2 MPa · 泊松比 %3")
            .arg(portsText).arg(m["youngModulus"].toDouble(210000.)).arg(m["poissonRatio"].toDouble(.3)));
        f.status->clear();
        showDamping();reset();
    };
    auto read=[&]{
        auto s=NativeFlexSettings::read(draft,imported);
        s.dampingType=damping->currentIndex()==3?-1:damping->currentIndex();
        auto numberValid=[&](QLineEdit* edit,double& v){
            if(!edit->isEnabled())return true;
            const QString unit=edit==mass?"1/s":edit==stiff?"s":edit==cutoff?"Hz":"1";
            error.clear();
            return parsePhysicalValue(edit->text(),unit,v,error) && std::isfinite(v) && v>=0;
        };
        if(!numberValid(mass,s.mass)||!numberValid(stiff,s.stiffness)||!numberValid(cutoff,s.cutoff)||!numberValid(ratio,s.ratio)){
            f.status->setText(error.isEmpty()?"阻尼和截止频率应为非负数。":error);return false;
        }
        s.write(draft,imported);
        if(!imported){
            draft["modeCount"]=modes->value();
            if(reduction->currentIndex()>0 && reduction->isEnabled())draft["reductionMethod"]=reduction->currentData().toString();
            else draft.remove("reductionMethod");
        }
        return true;
    };
    QObject::connect(body,qOverload<int>(&QComboBox::currentIndexChanged),&f.dialog,select);
    QObject::connect(damping,qOverload<int>(&QComboBox::currentIndexChanged),&f.dialog,showDamping);
    QObject::connect(field,qOverload<int>(&QComboBox::currentIndexChanged),&f.dialog,reset);
    QObject::connect(ports,&QPushButton::clicked,&f.dialog,[&]{
        if(read() && editFlexInterfaces(&f.dialog,ctx.model,ctx.doc,draft)){
            const auto plan=planFlexInterfaces(ctx.doc,draft);
            const bool independent=draft.value("interfaceMode")=="Independent";
            reduction->setEnabled(independent);
            const int count=independent?(plan.ports.isEmpty()?plan.attachments.size():plan.ports.size()):1;
            material->setText(QString("已核对 %1 个运动副、%2 组接口。").arg(plan.attachments.size()).arg(count));
            values->setRowCount(0);modalCsv->setEnabled(false);
        }
    });
    auto prepare=[&](NativeMotionInput& input){
        if(!read())return false;
        if(!prepareAutoFlexDefinition(ctx.model,ctx.doc,draft,input,error)||!input.geometry||input.geometry->flexBodies.empty()){
            f.status->setText(error.isEmpty()?"找不到有效网格。":error);return false;
        }
        return true;
    };
    QObject::connect(deck,&QPushButton::clicked,&f.dialog,[&]{
        NativeMotionInput input;if(!prepare(input))return;
        auto file=QFileDialog::getSaveFileName(&f.dialog,"导出固定接口模态模型","固定接口模态.bdf","BDF (*.bdf);;INP (*.inp)");
        if(file.isEmpty())return;
        FlexDeckSummary summary;
        f.status->setText(exportFlexModalDeck(input.geometry->flexBodies.front(),file,summary,error)?summary.description():error);
    });
    auto invalidate=[&]{modalCsv->setEnabled(false);values->setRowCount(0);};
    for(auto* box:{damping,reduction})QObject::connect(box,qOverload<int>(&QComboBox::currentIndexChanged),&f.dialog,invalidate);
    QObject::connect(modes,qOverload<int>(&QSpinBox::valueChanged),&f.dialog,invalidate);
    for(auto* edit:{ratio,mass,stiff,cutoff})QObject::connect(edit,&QLineEdit::textChanged,&f.dialog,invalidate);
    QObject::connect(modalCsv,&QPushButton::clicked,&f.dialog,[&]{
        const auto path=QFileDialog::getSaveFileName(&f.dialog,"导出频率与振型","频率与振型.csv","CSV (*.csv)");
        if(path.isEmpty())return;
        const bool ok=background(&f.dialog,"正在导出振型…",[&](auto&,auto&){return exportFlexModesCsv(path,modal,error);});
        f.status->setText(ok?"已保存 "+path:error);
    });
    QObject::connect(inspect,&QPushButton::clicked,&f.dialog,[&]{
        invalidate();
        NativeMotionInput input;
        if(imported ? !read() : !prepare(input))return;
        const auto path=imported?resolveMnfAssetOnDisk(ctx.rec,draft.value("mnfFile").toString()):QString();
        modal={};error.clear();
        bool ok=background(&f.dialog,imported?"读取模态数据…":"计算固定接口模态…",[&](auto& stop,auto& progress){
            if(imported)return readMnfSelection(path,draft,modal,error);
            SolverCallbacks cb;cb.stopRequested=[&]{return stop.load();};cb.progress=[&](double v){progress=int(100*v);};
            return inspectNativeFlexModes(input,draft["id"].toInt(),modal,error,cb)==SolveStatus::Completed;
        });
        if(!ok){f.status->setText(error.isEmpty()?"已取消模态检查。":error);return;}
        modalCsv->setEnabled(true);
        const auto s=NativeFlexSettings::read(draft,imported);
        const auto& frequencies=modal.modalBasis.frequenciesHz;
        values->setRowCount(int(frequencies.size()));
        for(int i=0;i<values->rowCount();++i) {
            const auto& ids=modal.modalBasis.sourceModeIds;
            values->setItem(i,0,new QTableWidgetItem(QString::number(std::size_t(i)<ids.size()?ids[i]:i+1)));
            values->setItem(i,1,new QTableWidgetItem(QString::number(frequencies[i],'g',9)));
            values->setItem(i,2,new QTableWidgetItem(QString::number(s.dampingRatio(frequencies[i]),'g',8)));
        }
        f.status->setText(QString("共 %1 阶").arg(values->rowCount()));
    });
    QObject::connect(scan,&QPushButton::clicked,&f.dialog,[&]{
        reset();scope=-1;
        const int bodyId=draft["targetBodyId"].toInt(-1);
        for(size_t i=0;i<res->flexBodies.size();++i) if(res->flexBodies[i].bodyId==bodyId){scope=int(i);break;}
        if(scope<0){f.status->setText("当前求解记录没有该柔性体，请先求解。");return;}
        // 以归档的求解几何为准。求解器内部用 mN/mm²，材料面板和应力恢复使用 MPa。
        const auto material=snapshot->document.entity(group,draft["id"].toInt())["material"].toObject();
        double young=material["youngModulus"].toDouble();
        double poisson=material["poissonRatio"].toDouble(.3);
        if(snapshot->geometry)for(const auto& prepared:snapshot->geometry->flexBodies) {
            if(prepared.bodyId!=bodyId || prepared.id!=res->flexBodies[scope].flexId)continue;
            young=prepared.youngModulus/1000.;
            poisson=prepared.poissonRatio;
            break;
        }
        if(!(young>0.)) {f.status->setText("求解记录缺少材料弹性模量，无法恢复应力。");return;}
        auto quantity=FlexDynamicQuantity(field->currentData().toInt());
        bool ok=background(&f.dialog,"恢复节点应力与位移…",[&](auto& stop,auto& progress) {
            std::vector<MxFlexStressEvaluator> evaluators(res->flexBodies.size());
            if(!evaluators[scope].build(res->flexBodies[scope],young,poisson))return false;
            progress=25;
            if(stop)return false;
            envelope.scan(*res,evaluators,quantity);peak=envelope.peak(*res,evaluators,scope);
            return peak.valid;
        });
        if(!ok){f.status->setText("无法恢复当前物理量或已取消检查。请核对网格、材料与模态数据。");return;}
        f.status->setText(QString("节点 %1  ·  峰值 %2 %3  ·  %4 s  ·  第 %5 帧  ·  有效 %6 帧")
            .arg(peak.nodeNumber).arg(peak.peakAbsSignedValue,0,'g',9).arg(peak.unit).arg(peak.peakTimeSec,0,'g',9)
            .arg(peak.peakFrameIndex+1).arg(peak.validFrames));
        jump->setEnabled(true);out->setEnabled(true);loadout->setEnabled(joint->count()>0);
    });
    QObject::connect(out,&QPushButton::clicked,&f.dialog,[&]{
        auto file=QFileDialog::getSaveFileName(&f.dialog,"导出节点包络","峰值包络.csv","CSV (*.csv)");
        if(!file.isEmpty())f.status->setText(envelope.exportCsv(*res,scope,file,error)?"已保存 "+file:error);
    });
    QObject::connect(loadout,&QPushButton::clicked,&f.dialog,[&]{
        auto file=QFileDialog::getSaveFileName(&f.dialog,"导出峰值帧载荷","峰值帧载荷.csv","CSV (*.csv)");
        if(file.isEmpty())return;
        NativeLoadExportOptions opt;opt.frameIndex=peak.peakFrameIndex;opt.frames=NativeLoadFrames::Specified;
        f.status->setText(exportNativeLoads(file,*snapshot,*res,{"joints",joint->currentData().toInt()},opt,error)?"已保存 "+file:error);
    });
    QObject::connect(jump,&QPushButton::clicked,&f.dialog,[&]{
        const int code=field->currentData().toInt();
        const int scenario=run->first;
        f.dialog.reject();
        seekTrialFrame(scenario,peak.peakFrameIndex,code);
    });
    QObject::connect(apply,&QPushButton::clicked,&f.dialog,[&]{
        if(!read())return;
        updateRow(ctx.doc,group,draft);ctx.commit("柔性接口与阻尼");f.dialog.accept();
    });
    select();f.dialog.exec();
}
}
