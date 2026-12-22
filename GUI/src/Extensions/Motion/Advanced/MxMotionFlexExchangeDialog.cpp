#include "TrialPanels.h"
#include "NativeFlexExchange.h"
#include <QInputDialog>
#include <QTextStream>
#include <QRegularExpression>
#include <QCoreApplication>
namespace MxMotionExt::Trial {
bool editFlexInterfaces(QWidget*,Model*,const NativeMotionDocument&,QJsonObject&);

void flexExchange(Context& ctx,bool groupsOnly) {
    QStringList names;QVector<int> ids;
    const auto bodyNames=MxMateJoints::objectLabels(ctx.doc.collection("autoFlexBodies"),"柔性体");
    for (const auto& v:ctx.doc.collection("autoFlexBodies")) {
        const auto row=v.toObject();
        if(!row.value("enabled").toBool(true) || row.value("id").toInt(-1)<0)continue;
        ids<<row["id"].toInt();
        names<<bodyNames.value(ids.last());
    }
    if(ids.isEmpty()){ctx.warn("请先创建或启用自动柔性体。");return;}
    int index=0;
    if(ids.size()>1){
        bool ok=false;
        index=names.indexOf(QInputDialog::getItem(ctx.parent,"选择柔性体","构件",names,0,false,&ok));
        if(!ok || index<0)return;
    }
    const int autoFlexId=ids.at(index);
    auto draft=ctx.doc.entity("autoFlexBodies",autoFlexId);
    if(groupsOnly) {
        if(editFlexInterfaces(ctx.parent,ctx.model,ctx.doc,draft) && draft!=ctx.doc.entity("autoFlexBodies",autoFlexId)){
            updateRow(ctx.doc,"autoFlexBodies",draft);
            ctx.commit("更新柔性体接口分组");
        }
        return;
    }
    MotionOcc::NativeMotionInput prepared;
    MotionOcc::FlexDeckSummary summary;
    QString error;
    const MotionOcc::NativeFlexGeometry* mesh=nullptr;
    if(prepareAutoFlexDefinition(ctx.model,ctx.doc,draft,prepared,error) && prepared.geometry)
        for(const auto& element:prepared.geometry->flexBodies)
            if(element.id==autoFlexId) {mesh=&element;break;}
    if(!mesh || !MotionOcc::inspectFlexModalDeck(*mesh,summary,error)) {
        if(error.isEmpty())error="请启用当前柔性体并完成体网格剖分。";
        MechMainWindow::mFramelessMessageBox::warning(ctx.parent,"固定接口模态计算模型",error);
        return;
    }
    MechMainWindow::mFramelessDialog dlg(ctx.parent);
    dlg.setObjectName("mxFlexDeckDialog");dlg.setWindowTitle("固定接口模态计算模型");dlg.resize(664,468);
    const int gap=6;
    auto* content=new QWidget(&dlg);
    auto* root=new QVBoxLayout(content); root->setContentsMargins(2*gap,2*gap,2*gap,2*gap);root->setSpacing(gap);
    const auto name=ctx.doc.entity("autoFlexBodies",autoFlexId)["name"].toString("柔性体");
    auto* form=new QFormLayout;form->setVerticalSpacing(gap);
    auto field=[&](QString title,QString value) {
        auto* label=new QLabel;
        label->setTextFormat(Qt::PlainText);label->setText(value);label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        form->addRow(title,label);
    };
    field("构件",names.at(index));
    field("体网格",QString("%1 个节点　%2 个四面体　质量 %3 kg").arg(summary.nodes).arg(summary.cells).arg(summary.massKg,0,'g',9));
    field("材料",QString("弹性模量 %1 MPa　泊松比 %2　密度 %3 kg/m³")
        .arg(mesh->youngModulus*.001,0,'g',9).arg(mesh->poissonRatio,0,'g',7).arg(mesh->density*1.e9,0,'g',9));
    field("模态提取",QString("无阻尼　最多 %1 阶　%2").arg(summary.modes)
        .arg(summary.upperHz>0?QString("截止 %1 Hz").arg(summary.upperHz):QStringLiteral("不限制上限频率")));
    field("边界条件",QString("%1 组接口　%2 个节点固定 X、Y、Z 平移").arg(summary.ports).arg(summary.fixed));
    field("文件单位","N、mm、s、t");
    root->addLayout(form);
    QStringList diagnostics;
    const auto groups=MotionOcc::resolveFlexAttachmentGroups(*mesh,diagnostics);
    const auto source=mesh->definition["mesh"].toObject()["nodeIds"].toArray();
    auto nodeId=[&](int index){return source.isEmpty()?index+1:source.at(index).toInt();};
    auto* table=new QTableWidget(summary.ports,4);
    table->setObjectName("mxFlexDeckPorts");
    table->setHorizontalHeaderLabels({"接口组","关联运动副","节点数","计算文件节点号"});
    table->verticalHeader()->hide();table->setAlternatingRowColors(true);
    table->verticalHeader()->setDefaultSectionSize(26);
    table->setSelectionBehavior(QTableView::SelectRows);table->setEditTriggers(QTableView::NoEditTriggers);
    table->setColumnWidth(0,65);table->setColumnWidth(1,182);table->setColumnWidth(2,69);
    table->horizontalHeader()->setSectionResizeMode(3,QHeaderView::Stretch);
    const auto jointNames=MxMateJoints::objectLabels(ctx.doc.collection("joints"),"运动副");
    for(int i=0;i<summary.ports;++i) {
        QStringList joints,ids;
        if(i<int(mesh->interfaceJointGroups.size())) for(int id:mesh->interfaceJointGroups[i])
            joints<<jointNames.value(id,"运动副");
        for(int node:groups[i])ids<<QString::number(nodeId(node));
        QStringList row{QString::number(i+1),joints.isEmpty()?QStringLiteral("附着节点"):joints.join("、"),
            QString::number(groups[i].size()),ids.join(", ")};
        for(int k=0;k<row.size();++k) {
            auto* cell=new QTableWidgetItem(row[k]);cell->setToolTip(row[k]);table->setItem(i,k,cell);
        }
    }
    // 常用节点环完整换行，超大型网格可按接口选中并查看节点表。
    auto fitRows=[table]{
        for(int i=0;i<table->rowCount();++i) {
            auto* cell=table->item(i,3);
            if(!cell)continue;
            const int h=table->fontMetrics().boundingRect(QRect(0,0,qMax(80,table->columnWidth(3)-12),150),
                                                  Qt::TextWordWrap,cell->text().left(512)).height();
            table->setRowHeight(i,qBound(28,h+10,110));
        }
    };
    QTimer::singleShot(0,table,fitRows);
    QObject::connect(table->horizontalHeader(),&QHeaderView::sectionResized,table,[fitRows](int col,int,int){
        if(col==3)fitRows();
    });
    root->addWidget(table,1);
    auto* note=new QLabel;
    note->setObjectName("mxFlexDeckStatus");note->setWordWrap(true);note->hide();root->addWidget(note);
    auto* choose=new QComboBox;
    choose->setObjectName("mxFlexDeckFormat");
    choose->addItem("BDF  ·  固定接口模态","bdf");choose->addItem("INP  ·  固定接口模态","inp");
    auto* exportDeck=new QPushButton("导出计算文件…");exportDeck->setObjectName("mxFlexSaveDeck");
    exportDeck->setToolTip("仅导出当前构件和固定边界，不包括整机、外载与时程。");
    choose->setToolTip(exportDeck->toolTip());
    auto* exportNodes=new QPushButton("接口节点 CSV…");exportNodes->setObjectName("mxFlexSaveNodes");
    auto* close=new QPushButton("关闭");
    auto* buttons=new QHBoxLayout;buttons->addWidget(choose);buttons->addStretch();
    buttons->addWidget(exportNodes);buttons->addWidget(exportDeck);buttons->addWidget(close);
    root->addLayout(buttons);dlg.setContentWidget(content);
    QString base=name;base.replace(QRegularExpression(R"([\\/:*?"<>|])"),"_");
    auto save=[&](bool nodes) {
        const QString suffix=nodes?QString("csv"):choose->currentData().toString();
        const auto stem=base+(nodes?"_接口节点":"_固定接口模态");
        QFileDialog picker(&dlg,nodes?"导出接口节点":"导出固定接口模态计算模型",stem+"."+suffix,
                           suffix.toUpper()+" 文件 (*."+suffix+")");
        if(QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs))
            picker.setOption(QFileDialog::DontUseNativeDialog);
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setDefaultSuffix(suffix);
        if(picker.exec()!=QDialog::Accepted || picker.selectedFiles().isEmpty())return;
        const auto path=picker.selectedFiles().first();
        note->setToolTip({});note->show();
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
        note->setToolTip(path);
    };
    QObject::connect(exportDeck,&QPushButton::clicked,&dlg,[&]{save(false);});
    QObject::connect(exportNodes,&QPushButton::clicked,&dlg,[&]{save(true);});
    QObject::connect(close,&QPushButton::clicked,&dlg,&QDialog::accept);
    dlg.exec();
}
}
