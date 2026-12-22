#pragma execution_character_set("utf-8")
#include "TrialPanels.h"
#include "TrialReferenceGeometry.h"
#include "MotionMeasurementPanels.h"
#include <QMenu>
#include "TrialPropertyDock.h"
#include "MotionWorkbenchSignals.h"
#include <QJsonDocument>
#include <QSignalBlocker>
#include <QPointer>
#include <QApplication>

namespace MxMotionExt::Trial {
namespace {
using F=GeometryFile;
QString fileTitle(F type,bool sweep) {
    switch(type){
    case F::Stl:return "包络外表面.stl";
    case F::Faces:return "包络外表面.csv";
    case F::Poses:return "包络姿态.csv";
    case F::Contacts:return "包络边角接触.csv";
    case F::Info:return sweep?"包络说明.json":"轨迹说明.json";
    case F::Step:return sweep?"运动包络.step":"测点轨迹.step";
    default:return sweep?"包络检查.csv":"测点轨迹.csv";
    }
}
}
void saveGeometry(QWidget* owner,QLabel* status,const ReferenceGeometry& item,GeometryFile format) {
    QPointer<QLabel> liveStatus(status);
    const auto name=(format==F::Poses && item.sweep.cableId>=0) ?
        QString("线缆包络采样.csv"):fileTitle(format,item.envelope);
    const auto filter=format==F::Stl?"STL (*.stl)":format==F::Step?"STEP (*.step *.stp)":format==F::Info?"JSON (*.json)":"CSV (*.csv)";
    const auto title=format==F::Step && item.envelope?
        QString("保存运动包络（%1 个实体块）").arg(item.sweep.boxes):"保存 "+name.section('.',0,0);
    auto file=QFileDialog::getSaveFileName(owner,title,name,filter);
    if(file.isEmpty() || !liveStatus)return;
    QString error;
    const bool ok=background(owner,"正在写入 "+QFileInfo(file).fileName(),[&](auto& stop,auto& progress) {
        return item.save(format,file,error,[&](int p){progress=p;return !stop.load();});
    });
    if(liveStatus)liveStatus->setText(ok?"已保存 "+file:error.isEmpty()?"已取消写入。":error);
}
void addGeometryExports(QPushButton* button,bool sweep,std::function<void(GeometryFile)> save) {
    auto* menu=new QMenu(button);
    auto action=[&](const QString& label,F type){menu->addAction(label,button,[save,type]{save(type);});};
    if(sweep) {
        action("包络外表面  STL…",F::Stl);
        action("外表面三角形  CSV…",F::Faces);
        auto* samples=menu->addAction("采样姿态  CSV…",button,[save]{save(F::Poses);});
        QObject::connect(menu,&QMenu::aboutToShow,button,[button,samples]{
            samples->setText(button->property("mxCableEnvelope").toBool()?"线缆采样点  CSV…":"采样姿态  CSV…");
        });
        action("边角接触  CSV…",F::Contacts);
    }
    action("生成参数  JSON…",F::Info);
    auto* old=button->menu();button->setMenu(menu);if(old)old->deleteLater();
}

void referencePanel(QWidget*,int index) {
    auto* model=activeMeasurementModel();
    if(!model)return;
    const int modelId=model->getModelDataID();
    auto* panel=new PropertyDock("装配参考几何","mxMotionReferences");
    auto* base=panel->section("参考几何");
    auto* items=new QComboBox;items->setObjectName("mxReferenceItem");
    base->addRow(items);
    auto* details=panel->message(base,"mxReferenceDetails");
    auto* show=new QCheckBox("显示");show->setObjectName("mxReferenceVisible");
    show->setToolTip("控制所选几何在装配中的可见性，不改变生成时的姿态和质量属性。");
    auto* wire=new QCheckBox("棱线");wire->setObjectName("mxReferenceWire");
    wire->setToolTip("隐藏包络面，只显示原始网格的外轮廓与折角。");
    auto* smooth=new QCheckBox("平滑显示");smooth->setObjectName("mxReferenceSmooth");
    smooth->setToolTip("仅调整包络外观。导出与干涉检查始终采用原始几何。");
    base->addRow(panel->line({show,smooth,wire}));
    auto* save=new QPushButton("应用");save->setObjectName("mxReferenceApply");
    auto* remove=new QPushButton("删除");remove->setObjectName("mxReferenceRemove");
    remove->setToolTip("仅移除已添加的参考几何，保留原运动结果。可撤销。");
    base->addRow(panel->line({save,remove},true));
    auto* outputBox=panel->section("导出");
    auto* step=new QPushButton("导出 STEP");step->setObjectName("mxReferenceStep");
    auto* csv=new QPushButton("导出 CSV");csv->setObjectName("mxReferenceCsv");
    auto* more=new QPushButton("其他导出");more->setObjectName("mxReferenceMore");
    outputBox->addRow(panel->line({step,csv},true));
    outputBox->addRow(more);
    auto* status=panel->message(outputBox,"mxReferenceStatus");
    auto list=std::make_shared<QJsonArray>();
    const auto guard=QPointer<PropertyDock>(panel);
    const auto active=[=]()->QJsonObject{
        const auto row=items->currentIndex();
        return row>=0 && row<list->size()?list->at(row).toObject():QJsonObject();
    };
    const auto valid=[=]{
        if(!guard || activeMeasurementModel()!=model)return false;
        const auto& rec=MotionModelStore::instance().ensure(model);
        return rec.extDoc.root.value("motionReferenceGeometry").toArray()==*list;
    };
    const auto output=[=](F format){
        if(!valid() || active().isEmpty())return;
        const auto definition=active();
        ReferenceGeometry item;QString error;
        const bool ok=background(panel->window(),"正在恢复参考几何",[&](auto& stop,auto&){
            return !stop.load() && item.restore(definition,true,error) && !stop.load();
        });
        if(!valid())return;
        if(!ok){status->setText(error.isEmpty()?"已取消。":error);return;}
        saveGeometry(panel->window(),status,item,format);
        if(guard)outputBox->refreshLayout();
    };
    const auto refresh=[=]{
        const auto def=active();
        const bool loaded=!def.isEmpty(),sweep=def["kind"]=="Sweep";
        const bool checked=show->isChecked();
        wire->setEnabled(loaded && checked);
        smooth->setEnabled(loaded && checked && !wire->isChecked());
        save->setEnabled(loaded && (checked!=def["visible"].toBool(true) ||
            (sweep && (wire->isChecked()!=def["wire"].toBool() || smooth->isChecked()!=def["smooth"].toBool()))));
    };
    const auto redraw=[=]{
        const auto def=active();
        const bool loaded=!def.isEmpty(),sweep=def["kind"]=="Sweep";
        status->clear();
        for(auto* b:{step,csv,more,remove})b->setEnabled(loaded);
        items->setEnabled(loaded);
        items->setToolTip(loaded?items->currentText()+"\n按 F2 可在模型树中重命名。":
            QStringLiteral("在运动结果中生成测点轨迹或运动包络，选择“添加至装配”。"));
        show->setEnabled(loaded);show->setChecked(loaded && def["visible"].toBool(true));
        wire->setVisible(sweep);wire->setChecked(sweep && def["wire"].toBool());
        smooth->setVisible(sweep);smooth->setChecked(sweep && def["smooth"].toBool());
        refresh();
        if(!loaded) {
            details->setText("暂无参考几何。");
            details->setToolTip(items->toolTip());
        }else{
            more->setProperty("mxCableEnvelope",def.contains("cableId"));
            addGeometryExports(more,sweep,output);
            auto body=def["referenceBodyId"].toInt(-1);
            const auto names=MxMateJoints::objectLabels(measurementDocument().collection("bodies"),"运动体");
            QString description=QString("%1  %2 至 %3 s\n%4")
                .arg(def["partial"].toBool()?"部分结果":"完整结果").arg(def["firstTime_s"].toDouble())
                .arg(def["lastTime_s"].toDouble()).arg(body<0?"世界坐标系":names.value(body,"运动体")+" 随动系");
            if(sweep)description+=QString(def.contains("cableId")?"\n%1 次线缆采样，网格边长 %2 mm\n近似体积 %3 mm³":"\n%1 个姿态，网格边长 %2 mm\n近似体积 %3 mm³")
                .arg(def["poses"].toInt()).arg(def["cell_mm"].toDouble()).arg(def["volume_mm3"].toDouble(),0,'g',8);
            else description+=QString("\n%1，%2 个样本\n圆弧 %3 段，直线 %4 段")
                .arg(def["source"].toString()).arg(def["samples"].toArray().size())
                .arg(def["arcs"].toInt()).arg(def["segments"].toInt());
            if(sweep && (def["edgeContacts"].toInt() || def["cornerContacts"].toInt()))
                description+=QString("\n多面共边 %1 条，角接触 %2 处").arg(def["edgeContacts"].toInt()).arg(def["cornerContacts"].toInt());
            details->setText(description);
            details->setToolTip(def["notes"].toString());
            csv->setToolTip(sweep?"导出包络参数与检查结果。":"导出每一帧的时间和测点坐标。");
            step->setToolTip(sweep?QString("导出 %1 个实体块，保留块间贴合面。仅需外表面时可导出 STL。")
                             .arg(def["blocks"].toInt()):"导出由直线与圆弧拟合的轨迹。");
        }
        base->refreshLayout();outputBox->refreshLayout();
    };
    const auto reload=[=](int at){
        if(!guard || activeMeasurementModel()!=model)return;
        *list=MotionModelStore::instance().ensure(model).extDoc.root.value("motionReferenceGeometry").toArray();
        QSignalBlocker lock(items);items->clear();
        for(const auto& v:*list)items->addItem(v.toObject()["name"].toString());
        if(items->count())items->setCurrentIndex(qBound(0,at,items->count()-1));
        PropertyDock::compact(items);redraw();
    };
    const auto apply=[=](bool erase){
        if(!valid()){reload(items->currentIndex());return;}
        auto doc=measurementDocument();
        const int at=items->currentIndex();
        auto values=doc.root["motionReferenceGeometry"].toArray();
        if(values!=*list || at<0 || at>=values.size()){reload(at);return;}
        if(erase)values.removeAt(at);
        else {
            auto def=active();
            def["visible"]=show->isChecked();
            if(def["kind"]=="Sweep"){def["wire"]=wire->isChecked();def["smooth"]=smooth->isChecked();}
            values[at]=def;
        }
        if(values.isEmpty())doc.root.remove("motionReferenceGeometry");else doc.root["motionReferenceGeometry"]=values;
        commitTrialEdit(model,doc,erase?"删除装配参考几何":"更新装配参考几何");
        refreshReferences(modelId);
        if(guard)reload(at);
    };
    for(auto* check:{show,wire,smooth})QObject::connect(check,&QCheckBox::toggled,panel,refresh);
    QObject::connect(items,qOverload<int>(&QComboBox::currentIndexChanged),panel,redraw);
    QObject::connect(save,&QPushButton::clicked,panel,[=]{apply(false);});
    QObject::connect(remove,&QPushButton::clicked,panel,[=]{apply(true);});
    QObject::connect(step,&QPushButton::clicked,panel,[=]{output(F::Step);});
    QObject::connect(csv,&QPushButton::clicked,panel,[=]{output(F::Table);});
    QObject::connect(MotionWorkbenchSignals::instance(),&MotionWorkbenchSignals::extendedDocumentChangedSig,panel,[=](int id){
        if(id==modelId && !valid())reload(items->currentIndex());
    });
    reload(index);panel->present();
}
}
