#include "TrialPanels.h"
#include "NativePhysicalInput.h"
#include "NativeMotionGeometry.h"

#include "Engine/NativeFlexInterfaces.h"
#include "Engine/NativeMotionSolver.h"
#include "mFramelessDialog.h"

#include <QComboBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace MxMotionExt::Trial {
namespace {
QString coordinate(const QVector3D& p) {
    return QString("%1, %2, %3").arg(p.x(),0,'g',7).arg(p.y(),0,'g',7).arg(p.z(),0,'g',7);
}
QString nodeList(const QJsonArray& group) {
    QStringList ids;
    for (const auto& item:group) ids<<QString::number(item.toInt()+1);
    return ids.join(", ");
}
}

bool editFlexInterfaces(QWidget* parent,Model* md,
                        const MotionOcc::NativeMotionDocument& model, QJsonObject& definition) {
    const auto original=MotionOcc::planFlexInterfaces(model,definition);
    const auto oldPorts=definition.value("interfaceJointGroups").toArray();
    const auto oldNodes=definition.value("attachGroups").toArray();
    MechMainWindow::mFramelessDialog dlg(parent);
    dlg.setWindowTitle("柔性体接口分组");
    dlg.setObjectName("mxFlexInterfaces");
    dlg.resize(920,474);
    auto* content=new QWidget(&dlg);
    auto* layout=new QVBoxLayout(content);
    const auto gap=6;
    const int height=26;
    layout->setContentsMargins(2*gap,2*gap,2*gap,2*gap);
    layout->setSpacing(gap);
    auto* top=new QHBoxLayout;
    auto* mode=new QComboBox(content);
    mode->setObjectName("mxInterfaceMode");
    mode->addItem("共享一个刚体接口","SharedBody");
    mode->addItem("按分组设置独立接口","Independent");
    mode->setCurrentIndex(definition.value("interfaceMode")=="Independent"?1:0);
    top->addWidget(new QLabel("耦合方式",content));
    top->addWidget(mode);
    top->addStretch();
    auto* smart=new QCheckBox("自动识别共点",content);
    smart->setToolTip("同轴且连接不同构件的共点旋转副自动共用柔性接口，保留各自的约束和反力。取消勾选后可手动设置。");
    smart->setObjectName("mxFlexAutoGroup");
    smart->setChecked(oldPorts.isEmpty() && oldNodes.isEmpty() && definition.value("attachPoints").toArray().isEmpty() &&
                      definition.value("attachPointPositions").toArray().isEmpty());
    auto* tol=new QLineEdit(QString::number(definition.value("interfaceMergeToleranceMm").toDouble(.001),'g',8),content);
    tol->setObjectName("mxFlexMergeTolerance");tol->setMaximumWidth(92);
    top->addWidget(smart);top->addWidget(new QLabel("容差 (mm)",content));top->addWidget(tol);
    auto* restore=new QPushButton("按位置分组",content);
    restore->setToolTip("按位置显示候选分组。同轴且连接不同构件的旋转副自动共用柔性接口，仍分别输出反力。");
    top->addWidget(restore);
    layout->addLayout(top);
    auto* table=new QTableWidget(original.attachments.size(),6,content);
    table->setObjectName("mxInterfaceAssignments");
    table->setHorizontalHeaderLabels({"运动副","另一连接体","装配位置 / mm","轴向","组号","局部节点序号"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(height+gap);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(4,QHeaderView::Fixed);
    table->setColumnWidth(4,68);
    table->setAlternatingRowColors(true);
    QVector<QSpinBox*> groups;
    QVector<QLineEdit*> patches;
    const auto jointNames=MxMateJoints::objectLabels(model.collection("joints"),"运动副");
    for (int r=0;r<original.attachments.size();++r) {
        const auto& joint=original.attachments[r];
        const QStringList cells={jointNames.value(joint.joint,MxMateJoints::cleanLabel(joint.name,"运动副")),
                                 MxMateJoints::cleanLabel(joint.otherName,"连接体"),
                                 coordinate(joint.point),coordinate(joint.axis)};
        for (int c=0;c<4;++c) {
            auto* item=new QTableWidgetItem(cells[c]);
            item->setToolTip(joint.note.isEmpty()?cells[c]:cells[c]+"\n"+joint.note);
            if (!joint.note.isEmpty() && c==0) item->setForeground(QColor("#a45508"));
            table->setItem(r,c,item);
        }
        int group=joint.suggestedGroup;
        for (int p=0;p<oldPorts.size();++p)
            if (oldPorts.at(p).toArray().contains(joint.joint)) group=p+1;
        auto* spin=new QSpinBox(table);
        spin->setRange(1,std::max(1,original.attachments.size()));
        spin->setValue(group);
        spin->setToolTip("相同组号的运动副共同连接到一个接口，组号按从小到大保存。");
        groups.append(spin);
        table->setCellWidget(r,4,spin);
        auto* edit=new QLineEdit(table);
        edit->setPlaceholderText("自动");
        edit->setToolTip("局部网格节点从 1 开始，以逗号分隔。同组只需填写一行。重合点分属不同组时，每组需至少三个不共线的节点，组间不能复用。");
        if (group<=oldNodes.size()) edit->setText(nodeList(oldNodes.at(group-1).toArray()));
        patches.append(edit);
        table->setCellWidget(r,5,edit);
    }
    layout->addWidget(table,1);
    auto* details=new QLabel(content);
    details->setObjectName("mxInterfaceFeedback");
    details->setTextFormat(Qt::PlainText);
    details->setWordWrap(true);
    details->setText(original.diagnostics.join("。"));
    layout->addWidget(details);
    auto* actions=new QHBoxLayout;
    auto* verify=new QPushButton("检查分组",content);
    auto* save=new QPushButton("确认分组",content);
    auto* cancel=new QPushButton("取消",content);
    verify->setObjectName("mxCheckFlexGroups");
    save->setObjectName("mxSaveFlexGroups");
    verify->setToolTip("用当前运动副、材料和网格检查每组的节点、约束位置与对应关系。");
    save->setToolTip("检查通过后保存分组。此操作可以撤销。");
    cancel->setToolTip("放弃本次分组修改。");
    actions->addStretch();
    for (auto* b : {verify,save,cancel}) {b->setFixedHeight(height);b->setMinimumWidth(88);actions->addWidget(b);}
    layout->addLayout(actions);
    auto setAutomatic=[&](QJsonObject& draft) {
        double limit=0.;QString error;
        if(!MotionOcc::parsePhysicalValue(tol->text(),"mm",limit,error) || limit<0.) {
            details->setText(error.isEmpty()?"容差不能小于零。":error);
            return false;
        }
        draft["interfaceMode"]="Independent";
        draft["interfaceMergeToleranceMm"]=limit;
        for(auto key:{"interfaceJointGroups","attachGroups","attachPoints","attachPointPositions"})draft.remove(key);
        return true;
    };
    QVector<int> manualGroups;
    QStringList manualNodes;
    QString manualLimit;
    double suggestedLimit=-1.;
    // 预览和确认均以当前容差为准，不沿用打开窗口时的分组和冲突提示。
    auto suggest=[&](bool manual) {
        details->setToolTip({});
        auto draft=definition;
        if(!setAutomatic(draft))return;
        const auto plan=MotionOcc::planFlexInterfaces(model,draft);
        if(plan.attachments.size()!=groups.size()) {details->setText(plan.error);return;}
        for (int r=0;r<groups.size();++r) {
            const auto& joint=plan.attachments[r];
            groups[r]->setValue(joint.suggestedGroup);
            patches[r]->clear();
            for(int c=0;c<4;++c) {
                auto* cell=table->item(r,c);
                cell->setToolTip(joint.note.isEmpty()?cell->text():cell->text()+"\n"+joint.note);
                if(c==0)cell->setForeground(plan.needsReview && !joint.note.isEmpty()?QBrush(QColor("#a45508")):QBrush());
            }
        }
        if(manual || manualGroups.isEmpty())suggestedLimit=draft["interfaceMergeToleranceMm"].toDouble();
        if(manual) {
            manualGroups.clear();
            manualNodes.clear();
            smart->setChecked(false);
        }
        details->setText(plan.error.isEmpty()?plan.diagnostics.join("。"):plan.error);
    };
    auto sync=[&] {
        const bool independent=mode->currentIndex()==1;
        restore->setEnabled(independent && !groups.isEmpty());
        smart->setEnabled(independent);
        tol->setEnabled(independent && smart->isChecked());
        for (auto* spin:groups) spin->setEnabled(independent && !smart->isChecked());
        for (auto* edit:patches) edit->setEnabled(independent && !smart->isChecked());
        mode->setToolTip(independent?"同组运动副共享接口，不同组的接口可独立变形。":
            "所有连接区将随同一个刚体运动，接口之间不能独立变形。已指定的附着节点会保留。");
        if (groups.isEmpty()) details->setText("当前构件没有已启用的连接运动副，请在柔性体面板直接指定附着节点。");
        else if(independent && smart->isChecked())suggest(false);
        save->setEnabled(!groups.isEmpty() || !independent);
    };
    QObject::connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),&dlg,sync);
    QObject::connect(smart,&QCheckBox::toggled,&dlg,[&](bool automatic) {
        // 临时预览自动方案时保留手工草稿，只有按位置重新分组才替换它。
        if(automatic) {
            manualLimit=tol->text();
            for(auto* spin:groups)manualGroups.append(spin->value());
            for(auto* edit:patches)manualNodes.append(edit->text());
        } else if(!manualGroups.isEmpty()) {
            tol->setText(manualLimit);
            for(int r=0;r<groups.size();++r) {
                groups[r]->setValue(manualGroups[r]);
                patches[r]->setText(manualNodes[r]);
                for(int c=0;c<4;++c)table->item(r,c)->setToolTip(table->item(r,c)->text());
                table->item(r,0)->setForeground(QBrush());
            }
            manualGroups.clear();
            manualNodes.clear();
            details->setText("已恢复手动设置，可检查分组后确认。");
        }
        sync();
    });
    QObject::connect(restore,&QPushButton::clicked,&dlg,[&]{suggest(true);});
    QObject::connect(tol,&QLineEdit::editingFinished,&dlg,[&] {
        if(tol->isEnabled() && !groups.isEmpty())suggest(false);
    });
    auto check=[&](bool commit) {
        details->setToolTip({});
        QJsonObject draft=definition;
        draft["interfaceMode"]=mode->currentData().toString();
        draft.remove("interfaceJointGroups");
        const bool automatic=mode->currentIndex()==1 && smart->isChecked();
        if(automatic) {
            if(!setAutomatic(draft))return;
        } else if (mode->currentIndex()==1) {
            if(suggestedLimit>=0.) {
                draft["interfaceMergeToleranceMm"]=suggestedLimit;
                draft.remove("attachPoints");
                draft.remove("attachPointPositions");
            }
            QMap<int,QJsonArray> ports,sets;
            for (int r=0;r<groups.size();++r) {
                const int k=groups[r]->value();
                ports[k].append(original.attachments[r].joint);
                const auto words=patches[r]->text().split(QRegularExpression("[,，\\s]+"),QString::SkipEmptyParts);
                QJsonArray ids;
                for (const auto& word:words) {
                    bool ok=false;
                    const int n=word.toInt(&ok);
                    if (!ok || n<1) {details->setText(QString("第 %1 行需要正整数节点序号。").arg(r+1));return;}
                    if (ids.contains(n-1)) {details->setText(QString("第 %1 行节点序号重复。").arg(r+1));return;}
                    ids.append(n-1);
                }
                if (ids.isEmpty()) continue;
                if (sets.contains(k) && sets.value(k)!=ids) {
                    details->setText(QString("第 %1 组内节点表不一致，每组只需填写一行。").arg(k));return;
                }
                sets[k]=ids;
            }
            QJsonArray portList,patchList;
            for (auto it=ports.cbegin();it!=ports.cend();++it) {
                portList.append(it.value());
                if (sets.contains(it.key())) patchList.append(sets.value(it.key()));
            }
            draft["interfaceJointGroups"]=portList;
            if (!patchList.isEmpty()) {
                draft["attachGroups"]=patchList;
                draft.remove("attachPoints");draft.remove("attachPointPositions");
            } else draft.remove("attachGroups");
        }
        const auto checkPlan=MotionOcc::planFlexInterfaces(model,draft);
        if (!checkPlan.error.isEmpty()) {details->setText(checkPlan.error);return;}
        if(automatic)for(int i=0;i<checkPlan.attachments.size();++i) {
            groups[i]->setValue(checkPlan.attachments[i].suggestedGroup);patches[i]->clear();
        }
        auto copy=model;
        auto row=draft;
        row["enabled"]=true;
        updateRow(copy,"autoFlexBodies",row);
        const int bid=row.value("targetBodyId").toInt();
        auto data=copy.root.value("motionData").toObject();
        // 仅对当前构件检查装配和网格，允许其余构件尚在编辑。
        data["autoFlexBodies"]=QJsonArray{row};
        data["importedMnfBodies"]=QJsonArray{};
        copy.root["motionData"]=data;
        if (copy.collection("scenarios").isEmpty()) {
            updateRow(copy,"scenarios",{{"id",0},{"name","接口检查"},
                {"analysisType","Dynamic"},{"stepSize",.001},{"endTime",.01},{"gravity",QJsonObject{{"x",0},{"y",0},{"z",0}}}});
        }
        MotionOcc::NativeMotionInput input;
        QString reason;
        if (!prepareAutoFlexDefinition(md,copy,row,input,reason) || !input.geometry) {
            details->setText(reason.isEmpty()?"未能检查当前网格。":reason); return;
        }
        QStringList summary,nodeLists;
        for (const auto& f:input.geometry->flexBodies) if (f.bodyId==bid) {
            // 自动端口在缩减前按半径和网格选点，显式节点列表此时可能仍为空。
            std::vector<std::vector<int>> patches;
            QStringList diagnostics;
            try { patches=MotionOcc::resolveFlexAttachmentGroups(f,diagnostics); }
            catch(const std::exception& e){details->setText(QString::fromUtf8(e.what()));return;}
            catch(const QString& message){details->setText(message);return;}
            for (int i=0;i<int(patches.size());++i) {
                const auto& nodes=patches[size_t(i)];
                QStringList ids;
                for (int node:nodes) if (ids.size()<8) ids<<QString::number(node+1);
                summary<<QString("组 %1 有 %2 个节点").arg(i+1).arg(nodes.size());
                nodeLists<<summary.last()+QString("（%1%2）").arg(ids.join(", "),nodes.size()>8?"…":"");
            }
        }
        if (summary.isEmpty()) {details->setText("没有可用附着节点，请检查网格与连接半径。");return;}
        const auto result=summary.size()<=3?summary.join("　"):QString("已检查 %1 组接口").arg(summary.size());
        details->setText(checkPlan.needsReview?checkPlan.diagnostics.join("。")+"\n"+result:result);
        details->setToolTip((checkPlan.diagnostics+nodeLists).join("\n"));
        if (commit) { definition=draft;dlg.accept(); }
    };
    QObject::connect(verify,&QPushButton::clicked,&dlg,[&]{check(false);});
    QObject::connect(save,&QPushButton::clicked,&dlg,[&]{check(true);});
    QObject::connect(cancel,&QPushButton::clicked,&dlg,&QDialog::reject);
    sync();
    dlg.setContentWidget(content);
    return dlg.exec()==QDialog::Accepted;
}
} // namespace MxMotionExt::Trial
