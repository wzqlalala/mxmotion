#include "MxMotionWorkbench.h"
#include "MxMotionFlexInterfaceDialog.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "Engine/NativeFlexExchange.h"
#include "UiMetrics.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMainWindow>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>

namespace MxMotionUi {

int MxMotionWorkbench::chooseAutoFlexBody(int requested) {
    if(requested>=0 && !m_motionDoc.entity("autoFlexBodies",requested).isEmpty())return requested;
    QStringList names;
    QVector<int> ids;
    for(const auto& item:m_motionDoc.collection("autoFlexBodies")) {
        const auto row=item.toObject();
        if(!row.value("enabled").toBool(true))continue;
        int id=row["id"].toInt(-1);
        if(id<0)continue;
        names<<row["name"].toString("柔性体");
        ids<<id;
    }
    if(ids.isEmpty()) {
        MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,"选择柔性体",
            "请先在柔性体页创建或启用自动柔性体。已有网格可通过“导入网格建柔”载入。");
        return -1;
    }
    if(ids.size()==1)return ids.first();
    bool ok=false;
    auto name=QInputDialog::getItem(m_host.mainWindow,"选择柔性体","构件",names,0,false,&ok);
    const int index=names.indexOf(name);
    return ok && index>=0?ids.at(index):-1;
}

void MxMotionWorkbench::inspectFlexInterfaceGroups(int autoFlexId) {
    autoFlexId=chooseAutoFlexBody(autoFlexId);
    if(autoFlexId<0)return;
    auto draft=m_motionDoc.entity("autoFlexBodies",autoFlexId);
    if(!editFlexInterfaces(m_host.mainWindow,m_host,m_motionDoc,draft))return;
    if(draft!=m_motionDoc.entity("autoFlexBodies",autoFlexId))
        upsertMotionEntityLive("autoFlexBodies",draft,"更新柔性体接口分组");
    QString error;
    if(!m_motionDoc.bodyPartBindings.value(draft["targetBodyId"].toInt(-1)).isEmpty() &&
       !generateAndPreviewAutoFlexMesh(autoFlexId,false,&error))
        MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,"柔性体网格",error);
    syncViewportSymbolsAndPostFrame();
}

bool MxMotionWorkbench::prepareModalBody(int autoFlexId,MotionOcc::NativeMotionInput& prepared,QString& error) const {
    if (!m_host.assemblyDoc || !m_host.prototypeMeshes) {error="请先打开装配。";return false;}
    auto copy=m_motionDoc;
    auto data=copy.root.value("motionData").toObject();
    data["autoFlexBodies"]=QJsonArray{copy.entity("autoFlexBodies",autoFlexId)};
    data["importedMnfBodies"]=QJsonArray{};
    copy.root["motionData"]=data;
    if (copy.collection("scenarios").isEmpty())
        MxMotionCore::MxNextMotionBridge::upsertEntity(copy,"scenarios",{{"id",0},{"name","模态检查"},
            {"analysisType","Dynamic"},{"stepSize",.001},{"endTime",.01}});
    auto meshes=*m_host.prototypeMeshes;
    auto instances=m_host.instanceMeshes?*m_host.instanceMeshes:std::unordered_map<uint32_t,MxMesh::PartMeshData>{};
    return MxMotionCore::MxNextMotionBridge::prepareMotionInput(*m_host.assemblyDoc,meshes,copy,-1,prepared,error,
           {},&instances,m_host.protoMeshExcludedNodes);
}

void MxMotionWorkbench::openFlexDeckDialog(int autoFlexId) {
    autoFlexId=chooseAutoFlexBody(autoFlexId);
    if(autoFlexId<0)return;
    MotionOcc::NativeMotionInput prepared;
    MotionOcc::FlexDeckSummary summary;
    QString error;
    const MotionOcc::NativeFlexGeometry* mesh=nullptr;
    if(prepareModalBody(autoFlexId,prepared,error) && prepared.geometry)
        for(const auto& element:prepared.geometry->flexBodies)
            if(element.id==autoFlexId) {mesh=&element;break;}
    if(!mesh || !MotionOcc::inspectFlexModalDeck(*mesh,summary,error)) {
        if(error.isEmpty())error="请启用当前柔性体并完成体网格剖分。";
        MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,"固定接口模态计算模型",error);
        return;
    }
    MechMainWindow::mFramelessDialog dlg(m_host.mainWindow);
    dlg.setObjectName("mxFlexDeckDialog");dlg.setWindowTitle("固定接口模态计算模型");dlg.resize(664,468);
    const int gap=MxFunctions::UiMetrics::baseG();
    auto* root=new QVBoxLayout; root->setContentsMargins(2*gap,2*gap,2*gap,2*gap);root->setSpacing(gap);
    const auto name=m_motionDoc.entity("autoFlexBodies",autoFlexId)["name"].toString("柔性体");
    auto* form=new QFormLayout;form->setVerticalSpacing(gap);
    auto field=[&](QString title,QString value) {
        auto* label=new QLabel;
        label->setTextFormat(Qt::PlainText);label->setText(value);label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        form->addRow(title,label);
    };
    field("构件",name);
    field("体网格",QString("%1 个节点　%2 个四面体　质量 %3 kg").arg(summary.nodes).arg(summary.cells).arg(summary.massKg,0,'g',9));
    field("材料",QString("弹性模量 %1 MPa　泊松比 %2　密度 %3 kg/m³")
        .arg(mesh->youngModulus*.001,0,'g',9).arg(mesh->poissonRatio,0,'g',7).arg(mesh->density*1.e9,0,'g',9));
    field("模态提取",QString("无阻尼　最多 %1 阶　%2").arg(summary.modes)
        .arg(summary.upperHz>0?QString("截止 %1 Hz").arg(summary.upperHz):QStringLiteral("不限制上限频率")));
    field("边界条件",QString("%1 组接口　%2 个节点固定 X、Y、Z 平移").arg(summary.ports).arg(summary.fixed));
    root->addLayout(form);
    QStringList diagnostics;
    const auto groups=MotionOcc::resolveFlexAttachmentGroups(*mesh,diagnostics);
    const auto source=mesh->definition["mesh"].toObject()["nodeIds"].toArray();
    auto nodeId=[&](int index){return source.isEmpty()?index+1:source.at(index).toInt();};
    auto* table=new QTableWidget(summary.ports,4);
    table->setObjectName("mxFlexDeckPorts");
    table->setHorizontalHeaderLabels({"接口组","关联运动副","节点数","计算文件节点号"});
    table->verticalHeader()->hide();table->setAlternatingRowColors(true);
    table->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
    table->setSelectionBehavior(QTableView::SelectRows);table->setEditTriggers(QTableView::NoEditTriggers);
    table->setColumnWidth(0,65);table->setColumnWidth(1,182);table->setColumnWidth(2,69);
    table->horizontalHeader()->setSectionResizeMode(3,QHeaderView::Stretch);
    for(int i=0;i<summary.ports;++i) {
        QStringList joints,ids;
        if(i<int(mesh->interfaceJointGroups.size())) for(int id:mesh->interfaceJointGroups[i])
            joints<<m_motionDoc.entity("joints",id)["name"].toString(QString("运动副 %1").arg(id));
        for(int node:groups[i])ids<<QString::number(nodeId(node));
        QStringList row{QString::number(i+1),joints.isEmpty()?QStringLiteral("附着节点"):joints.join("、"),
            QString::number(groups[i].size()),ids.join(", ")};
        for(int k=0;k<row.size();++k) {
            auto* cell=new QTableWidgetItem(row[k]);cell->setToolTip(row[k]);table->setItem(i,k,cell);
        }
    }
    root->addWidget(table,1);
    auto* note=new QLabel("N、mm、s、t  ·  单构件及固定边界，不含外载和时程");
    note->setToolTip("仅导出所选构件和固定边界，不包括整机、外载与时程。");
    note->setWordWrap(true);root->addWidget(note);
    auto* choose=new QComboBox;
    choose->setObjectName("mxFlexDeckFormat");
    choose->addItem("BDF  ·  固定接口模态","bdf");choose->addItem("INP  ·  固定接口模态","inp");
    auto* exportDeck=new QPushButton("导出计算文件…");exportDeck->setObjectName("mxFlexSaveDeck");
    auto* exportNodes=new QPushButton("接口节点 CSV…");exportNodes->setObjectName("mxFlexSaveNodes");
    auto* close=new QPushButton("关闭");
    auto* buttons=new QHBoxLayout;buttons->addWidget(choose);buttons->addStretch();
    buttons->addWidget(exportNodes);buttons->addWidget(exportDeck);buttons->addWidget(close);
    root->addLayout(buttons);dlg.setExternalLayout(root);
    QString base=name;base.replace(QRegularExpression(R"([\\/:*?"<>|])"),"_");
    auto save=[&](bool nodes) {
        const QString suffix=nodes?QString("csv"):choose->currentData().toString();
        const auto stem=base+(nodes?"_接口节点":"_固定接口模态");
        QFileDialog picker(&dlg,nodes?"导出接口节点":"导出固定接口模态计算模型",stem+"."+suffix,
                           suffix.toUpper()+" 文件 (*."+suffix+")");
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setDefaultSuffix(suffix);
        if(picker.exec()!=QDialog::Accepted || picker.selectedFiles().isEmpty())return;
        const auto path=picker.selectedFiles().first();
        if(QFileInfo(path).suffix().toLower()!=suffix) {
            note->setText("当前选择的格式为 "+suffix.toUpper()+"，请核对文件扩展名。");return;
        }
        if(nodes) {
            QSaveFile file(path);
            if(!file.open(QIODevice::WriteOnly)){note->setText(file.errorString());return;}
            QTextStream stream(&file);stream.setCodec("UTF-8");stream.setGenerateByteOrderMark(true);
            stream.setLocale(QLocale::c());stream.setRealNumberPrecision(17);
            stream<<"port_id,node_id,x_mm,y_mm,z_mm,fixed_x,fixed_y,fixed_z,joint_ids\r\n";
            for(size_t i=0;i<groups.size();++i) {
                QStringList joints;
                if(i<mesh->interfaceJointGroups.size())
                    for(int id:mesh->interfaceJointGroups[i])joints<<QString::number(id);
                for(int n:groups[i])
                    stream<<int(i)+1<<','<<nodeId(n)<<','<<mesh->nodes.at(n*3)<<','<<mesh->nodes.at(n*3+1)<<','
                          <<mesh->nodes.at(n*3+2)<<",1,1,1,"<<joints.join(' ')<<"\r\n";
            }
            stream.flush();
            if(stream.status()!=QTextStream::Ok || !file.commit()){note->setText(file.errorString());return;}
        } else if(!MotionOcc::exportFlexModalDeck(*mesh,path,summary,error)) {note->setText(error);return;}
        note->setText("已导出 "+QFileInfo(path).fileName());
        logMessage("已导出 "+path);
    };
    connect(exportDeck,&QPushButton::clicked,&dlg,[&]{save(false);});
    connect(exportNodes,&QPushButton::clicked,&dlg,[&]{save(true);});
    connect(close,&QPushButton::clicked,&dlg,&QDialog::accept);
    dlg.exec();
}
}
