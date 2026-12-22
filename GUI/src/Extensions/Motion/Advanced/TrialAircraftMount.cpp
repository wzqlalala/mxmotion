#pragma execution_character_set("utf-8")
#include "TrialPanels.h"
#include "TrialAircraftSystems.h"
#include "TrialPropertyDock.h"
#include "MotionMeasurementPanels.h"
#include "NativePhysicalInput.h"
#include "NativeAircraftStruts.h"
#include <QSignalBlocker>
#include <QPointer>

namespace MxMotionExt::Trial {
namespace {
class MountPanel final:public PropertyDock {
    Model* owner;
    NativeMotionDocument source;
    QComboBox *record, *top, *bottom;
    QLineEdit *name, *length, *side;
    QPushButton* remove;
    Fold *footer,*definition;
    QLabel *status,*pressure,*stroke,*piston;
    Air::Plan saved;
    QJsonObject characteristic;
    QLabel* kind;
    QString problem;
    QJsonArray records() const {return source.root.value("aircraftStruts").toArray();}
    void report(const QString& s) {
        status->setText(s);status->setStyleSheet(s.isEmpty()?"":"color:#b53726;");
        footer->setRowVisible(status,!s.isEmpty());
        if(!s.isEmpty())reveal(status);
    }
    void showValues(){
        const bool ok=problem.isEmpty();
        const auto type=Fleet::sys::Gas(characteristic.value("gas").toInt());
        kind->setText(ok?Fleet::gasTitle(type):"—");
        pressure->setText(ok && type!=Fleet::sys::Gas::Measured?QString::number(saved.p.precharge_Pa/1e6,'g',8)+" MPa":"—");
        stroke->setText(ok?QString::number(saved.p.maxStroke_m*1000,'g',8)+" mm":"—");
        piston->setText(ok?QString::number(saved.p.piston_m2*1e6,'g',8)+" mm²":"—");
        if(!ok)report(problem);
        else if(saved.p.autoCharge)report("请在油气支柱中直接给定初充绝压并应用。");
        else if(top->count()<2)report("请先在两个刚体上分别创建标记点。");
        else report({});
    }
    void fromProject() {
        problem.clear();saved={};characteristic={};
        if(source.root.contains("aircraft"))
            Air::Plan::read(source.root.value("aircraft").toObject(),saved,problem);
        saved.study=Air::Study::Drop;
        showValues();
    }
    void populate(QComboBox* box,int old) {
        box->clear();
        for(const auto& value:source.collection("markers")) {
            auto marker=value.toObject();
            const auto body=source.entity("bodies",marker.value("bodyId").toInt(-1));
            if(body.isEmpty())continue;
            const auto b=body.value("name").toString().trimmed(),m=marker.value("name").toString().trimmed();
            const QString full=(m.isEmpty()?QString("未命名标记点"):m)+" · "+(b.isEmpty()?QString("未命名刚体"):b);
            box->addItem(full,marker.value("id").toInt(-1));
            box->setItemData(box->count()-1,full,Qt::ToolTipRole);
        }
        compact(box);box->setCurrentIndex(box->findData(old));
        box->setToolTip(box->currentText());
    }
    void select() {
        const int k=record->currentIndex()-1;
        remove->setEnabled(k>=0);
        const auto row=k<0?QJsonObject{}:records().at(k).toObject();
        name->setText(row.value("name").toString("主起落架支柱"));
        length->setText(QString::number(row.value("length_mm").toDouble(500),'g',14));
        side->setText(QString::number(row.value("side_N").toDouble(),'g',14));
        populate(top,row.value("top").toInt(-1));populate(bottom,row.value("bottom").toInt(-1));
        if(k<0)fromProject();
        else {
            characteristic=row.value("characteristic").toObject();
            Fleet::sys::Oleo o;
            if(Air::Plan::read(row.value("settings").toObject(),saved,problem,row.contains("characteristic")) &&
               row.contains("characteristic")) Fleet::readOleo(characteristic,saved.p,o,problem);
            showValues();
            if(top->currentIndex()<0||bottom->currentIndex()<0)report("原安装点已失效，请重新选择。");
        }
    }
    void reload(int id) {
        const QSignalBlocker block(record);
        record->clear();record->addItem("新建支柱",-1);
        for(auto v:records())record->addItem(v.toObject().value("name").toString(),v.toObject().value("id").toInt());
        compact(record);record->setCurrentIndex(std::max(0,record->findData(id)));select();
    }
    void commit(bool erase,bool close) {
        if(activeMeasurementModel()!=owner){report("已切换工程，请重新打开。");return;}
        auto doc=measurementDocument();
        if(doc.root.value("aircraftStruts")!=source.root.value("aircraftStruts")||
           doc.collection("markers")!=source.collection("markers") || doc.collection("bodies")!=source.collection("bodies")) {
            report("支柱或安装点已更改，请重新打开。");return;
        }
        auto list=records();
        const int index=record->currentIndex()-1;
        int id=record->currentData().toInt();
        if(erase) {
            if(index<0)return;
            list.removeAt(index);id=-1;
            // 同时撤下只引用该支柱的曲线请求，避免后续导入时留下失效引用。
            auto md=doc.root.value("motionData").toObject();
            auto scenarios=md.value("scenarios").toArray();
            for(int i=0;i<scenarios.size();++i) {
                auto scene=scenarios[i].toObject();
                auto curves=scene.value("curveRequests").toArray();
                bool modified=false;
                for(int j=curves.size()-1;j>=0;--j) {
                    const auto curve=curves[j].toObject();
                    const auto type=curve.value("nativeSource").toString(curve.value("sourceType").toString());
                    if((type=="aircraftStruts"||type=="AircraftStrut")&&curve.value("sourceId").toInt(-1)==record->currentData().toInt()){
                        if(scene.contains("xAxisCurveRequestId")&&curve["requestId"]==scene["xAxisCurveRequestId"])
                            scene.remove("xAxisCurveRequestId");
                        curves.removeAt(j);modified=true;
                    }
                }
                if(modified){scene["curveRequests"]=curves;scenarios[i]=scene;}
            }
            if(scenarios!=md.value("scenarios").toArray()){
                md["scenarios"]=scenarios;doc.root["motionData"]=md;
            }
        } else {
            if(!problem.isEmpty()){report(problem);return;}
            if(top->currentIndex()<0||bottom->currentIndex()<0){report("请选择上、下安装点。");return;}
            if(name->text().trimmed().isEmpty()){report("请输入名称。");return;}
            QString error;
            double mm=0,load=0;
            if(!parsePhysicalValue(length->text(),"mm",mm,error)){length->setFocus();report("全伸长度　"+error);return;}
            if(!parsePhysicalValue(side->text(),"N",load,error)){side->setFocus();report("横向载荷　"+error);return;}
            const int i=top->currentData().toInt(),j=bottom->currentData().toInt();
            int next=1;
            for(auto value:list) {
                const auto v=value.toObject();
                const int key=v.value("id").toInt(-1);next=std::max(next,key+1);
                if(key==id)continue;
                const int a=v.value("top").toInt(-1),b=v.value("bottom").toInt(-1);
                if(v.value("name").toString().trimmed()==name->text().trimmed()) {report("名称已使用，请修改名称。");return;}
                if((a==i&&b==j)||(a==j&&b==i)){report("这两个安装点之间已经有油气支柱。");return;}
            }
            if(id<0)id=next;
            QJsonObject row{{"id",id},{"name",name->text().trimmed()},{"top",i},{"bottom",j},
                            {"length_mm",mm},{"side_N",load},{"settings",saved.encode()}};
            if(!characteristic.isEmpty())row["characteristic"]=characteristic;
            const QString why=aircraftMountIssue(doc,row);
            if(!why.isEmpty()){report(why);return;}
            if(index<0)list.append(row);else list[index]=row;
        }
        if(list.isEmpty())doc.root.remove("aircraftStruts");
        else doc.root["aircraftStruts"]=list;
        QPointer<MountPanel> self(this);
        commitTrialEdit(owner,doc,erase?"删除油气支柱":"安装油气支柱");
        if(!self||!isVisible())return;
        if(close){dismiss();return;}
        source=measurementDocument();reload(id);
    }
public:
    explicit MountPanel(Context& ctx,int selected):PropertyDock("安装支柱","mxAirMountPanel"),owner(ctx.model),source(ctx.doc) {
        definition=section("安装支柱");
        auto combo=[&](const char* label,const char* key) {
            auto* b=new QComboBox;b->setObjectName(key);definition->addRow(label,b);return b;
        };
        auto entry=[&](const char* label,const char* key) {
            auto* e=new QLineEdit;e->setObjectName(key);e->setMinimumWidth(0);
            e->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);definition->addRow(label,e);return e;
        };
        record=combo("支柱","mxAirRecord");name=entry("名称","mxAirName");
        top=combo("上安装点","mxAirTop");bottom=combo("下安装点","mxAirBottom");
        length=entry("全伸长 (mm)","mxAirLength");side=entry("横向载荷 (N)","mxAirSideLoad");
        length->setToolTip("支柱压缩行程等于全伸长度减去两安装点的当前距离。");
        side->setToolTip("给定的等效横向载荷仅用于计算轴承摩擦。");
        for(auto* marker:{top,bottom})connect(marker,&QComboBox::currentTextChanged,marker,&QWidget::setToolTip);
        auto* settings=section("支柱参数");
        kind=new QLabel;settings->addRow("气弹簧",kind);
        pressure=new QLabel;stroke=new QLabel;piston=new QLabel;
        settings->addRow("初充绝压",pressure);settings->addRow("额定行程",stroke);settings->addRow("活塞面积",piston);
        auto button=[&](QString text,const char* key,auto fn) {
            auto* b=new QPushButton(text);b->setObjectName(key);b->setMinimumWidth(0);
            b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            connect(b,&QPushButton::clicked,this,fn);return b;
        };
        auto* use=button("使用工程参数","mxAirUsePlan",[this]{fromProject();});
        use->setToolTip("读取油气支柱中已应用的参数，本次安装保存独立副本。");
        auto* load=button("载入方案","mxAirMountLoad",[this]{
            auto path=QFileDialog::getOpenFileName(this,"载入支柱方案",Air::exampleDirectory(),Air::planFilter(),nullptr,QFileDialog::DontUseNativeDialog);
            if(path.isEmpty())return;
            Air::Plan next;QString why;
            if(!Air::loadPlan(path,next,why)){report(why);return;}
            characteristic={};saved=next;saved.study=Air::Study::Drop;problem.clear();showValues();
        });
        settings->addRow(line({use,load},true));
        auto* fromSystem=button("使用航空装配支柱","mxAirUseSystem",[this]{
            if(activeMeasurementModel()!=owner){report("已切换工程，请重新打开。");return;}
            auto value=measurementDocument().root.value("aircraftSystem").toObject();
            if(value.isEmpty()){report("请先在航空装配中应用支柱参数。");return;}
            Fleet::Setup setup;QString why;
            if(!Fleet::Setup::read(value,setup,why)){report(why);return;}
            if(setup.plane.test==Fleet::sys::Test::Lower || setup.plane.test==Fleet::sys::Test::Raise) {
                report("请先在支柱示功或地面工况中应用支柱特性。");return;
            }
            saved.study=Air::Study::Drop;saved.p=setup.plane.common;
            characteristic=Fleet::encodeOleo(setup.plane.strut);problem.clear();showValues();
        });
        settings->addRow(fromSystem);
        footer=section("确认");status=message(footer,"mxAirMountStatus");
        remove=button("删除支柱","mxAirRemove",[this]{commit(true,false);});
        footer->addRow(remove);
        footer->addRow(line({button("确定","mxAirMountOk",[this]{commit(false,true);}),
            button("应用","mxAirMountApply",[this]{commit(false,false);}),
            button("取消","mxAirMountCancel",[]{dismiss();})},true));
        connect(record,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{select();});
        reload(selected>=0?selected:records().isEmpty()?-1:records().first().toObject().value("id").toInt());
        present(false);
    }
};
}  // namespace
void mountAircraftStrut(Context& ctx,int selected){new MountPanel(ctx,selected);}
}  // namespace MxMotionExt::Trial
