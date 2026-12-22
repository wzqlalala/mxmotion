#include "TrialPanels.h"
#include "TrialStudySolver.h"
#include "NativePhysicalInput.h"
#include "NativeMeasurements.h"
#include "NativeKinematicStudy.h"
#include "UiMetrics.h"
#include <QTabWidget>
#include <QTabBar>
#include <QSplitter>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include <QSlider>
#include <QJsonDocument>
#include <QAction>
#include <cmath>

namespace MxMotionExt::Trial {
namespace {
using namespace MxMotionUi;
using Samples=std::vector<std::array<double,8>>;

class SpatialCurve final: public QWidget {
    Samples baseline,candidate;
    int plane=0,index=0;
public:
    SpatialCurve(const SpatialResult& r,QWidget* owner):QWidget(owner),
        baseline(r.baseline.matchedPath),candidate(r.candidate.matchedPath){
        setMinimumSize(360,245);
        setObjectName("mxStudySpatialCurve");
    }
    void setProjection(int value){plane=value;update();}
    void setIndex(int value){index=value;update();}
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),palette().base());
        if(candidate.empty())return;
        const auto project=[&](const auto& a,int start){
            const double x=a[start],y=a[start+1],z=a[start+2];
            if(plane==1)return QPointF(x,-y);
            if(plane==2)return QPointF(x,-z);
            if(plane==3)return QPointF(y,-z);
            return QPointF((x-y)*.7071067812,(x+y-2*z)*.4082482905);
        };
        double l=1.e100,r=-1.e100,b=1.e100,t=-1.e100;
        auto expand=[&](QPointF v){l=std::min(l,v.x());r=std::max(r,v.x());b=std::min(b,v.y());t=std::max(t,v.y());};
        for(auto& a:candidate){expand(project(a,2));expand(project(a,5));}
        for(auto& a:baseline)expand(project(a,2));
        const auto canvas=QRectF(rect()).adjusted(42,48,-32,-38);
        const double scale=std::min(canvas.width()/std::max(.01,r-l),canvas.height()/std::max(.01,t-b));
        auto map=[&](const auto& a,int start){return (project(a,start)-QPointF(.5*(l+r),.5*(b+t)))*scale+canvas.center();};
        const QColor colorA("#AE631F"),colorB("#066CB6"),goal("#25804E");
        auto series=[&](const Samples& data,int start,QColor color,Qt::PenStyle style,const QString& name,int x){
            if(data.empty())return;
            QPainterPath path;path.moveTo(map(data.front(),start));
            for(auto& a:data)path.lineTo(map(a,start));
            p.setPen(QPen(color,2,style));p.drawPath(path);
            p.drawLine(x,22,x+32,22);
            p.setPen(palette().text().color());p.drawText(x+40,27,name);
            if(index>=0 && index<int(data.size())){
                auto at=map(data[index],start);p.setPen(QPen(color,2));
                p.setBrush(palette().base());p.drawEllipse(at,4.,4.);p.setBrush(Qt::NoBrush);
            }
        };
        series(baseline,2,colorA,Qt::DashLine,"原方案",22);
        series(candidate,2,colorB,Qt::SolidLine,"候选方案",150);
        series(candidate,5,goal,Qt::DotLine,"目标轨迹",285);
        const int selected=std::clamp(index,0,int(candidate.size())-1);
        auto marker=map(candidate[selected],2);
        p.setPen(QPen(colorB,1.5));p.setBrush(colorB);p.drawEllipse(marker,2.,2.);
        const double len=std::pow(10.,std::floor(std::log10(120./scale)));
        p.setPen(QPen(palette().text().color(),1.25));
        p.drawLine(QPointF(22,height()-17),QPointF(22+len*scale,height()-17));
        p.drawText(QPointF(30+len*scale,height()-13),QString("%1 mm").arg(len));
    }
};
QWidget* pathTab(const SpatialResult& result,QWidget* tabs) {
    auto* page=new QWidget(tabs);
    auto* layout=new QVBoxLayout(page);
    auto* view=new SpatialCurve(result,page);
    auto* combo=new QComboBox;combo->addItems({"轴测","XY 平面","XZ 平面","YZ 平面"});
    combo->setMinimumHeight(MxFunctions::UiMetrics::controlHeight());
    combo->setAccessibleName("轨迹投影");
    auto* step=new QSpinBox;step->setRange(1,int(result.candidate.matchedPath.size()));
    auto* slider=new QSlider(Qt::Horizontal);slider->setRange(1,step->maximum());
    auto* caption=new QLabel;caption->setTextFormat(Qt::PlainText);
    auto* table=new QTableWidget(3,5);table->setObjectName("mxSpatialPosition");
    table->verticalHeader()->hide();table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setHorizontalHeaderLabels({"位置","X (mm)","Y (mm)","Z (mm)","空间误差 (mm)"});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    const int rowHeight=std::max(MxFunctions::UiMetrics::controlHeight()+4,table->fontMetrics().height()+12);
    table->verticalHeader()->setDefaultSectionSize(rowHeight);
    table->setFixedHeight(3*rowHeight+std::max(40,table->horizontalHeader()->sizeHint().height())+10);
    layout->addWidget(row({combo,new QLabel("采样点"),step,slider,caption}));
    layout->addWidget(view,1);layout->addWidget(table);
    auto set=[a=result.baseline.matchedPath,c=result.candidate.matchedPath,table,view,slider,caption,step](int k){
        const int j=k-1;
        if(j<0 || j>=int(c.size()))return;
        slider->setValue(k);step->setValue(k);view->setIndex(j);
        caption->setText(QString("进度 %1%    时间 %2 s").arg(100*c[j][0],0,'f',1).arg(c[j][1],0,'g',8));
        for(int i=0;i<3;++i){
            const auto& sample=i==1?a:c;
            const int source=i?2:5;
            const QStringList name{"目标","原方案","候选方案"};
            table->setItem(i,0,new QTableWidgetItem(name[i]));
            for(int col=1;col<=4;++col) {
                QString text="—";
                if(j<int(sample.size())){
                    const auto& v=sample[j];
                    if(col<4)text=QString::number(v[source+col-1],'g',11);
                    else if(i)text=QString::number(std::hypot(v[2]-v[5],v[3]-v[6],v[4]-v[7]),'g',10);
                }
                auto* cell=new QTableWidgetItem(text);cell->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
                table->setItem(i,col,cell);
            }
        }
    };
    QObject::connect(combo,qOverload<int>(&QComboBox::currentIndexChanged),page,[view](int i){view->setProjection(i);});
    QObject::connect(step,qOverload<int>(&QSpinBox::valueChanged),page,set);
    QObject::connect(slider,&QSlider::valueChanged,page,[step](int i){step->setValue(i);});
    set(std::max(1,(step->maximum()+1)/2));
    return page;
}
QString sensorUnit(const NativeMotionDocument& doc,int id) {
    try {return nativeMeasureUnit(nativeMeasure(doc.entity("sensors",id),&doc));}
    catch(const std::exception&){return {};}
}
void choose(QComboBox* b,const QVariant& data) {
    if(b->findData(data)>=0)b->setCurrentIndex(b->findData(data));
}
}

void studyPanel(Context& ctx) {
    if(ctx.doc.collection("joints").isEmpty()){ctx.warn("请先定义运动副。");return;}
    auto block=ctx.doc.root["motionData"].toObject()["designOptimization"].toObject();
    auto config=block["config"].toObject();
    auto targets=config["targetTrajectory"].toArray();
    bool worldOnly=config["targetWorldOnly"].toBool() && !targets.isEmpty();
    SpatialResult result;
    bool have=result.load(block["result"].toObject());
    bool changed=false,verified=false,showingInitial=false;
    QString error;
    Form f(ctx.parent,"空间寻优","mxKinematicStudy",1010,780);
    f.status->setTextFormat(Qt::PlainText);
    auto* tabs=new QTabWidget;tabs->setObjectName("mxSpatialStudyTabs");
    tabs->tabBar()->setFont(f.status->font());
    f.root->setSpacing(MxFunctions::UiMetrics::rowGap());
    f.root->insertWidget(1,tabs,50);
    auto* page=new QWidget;
    auto* layout=new QVBoxLayout(page);
    tabs->addTab(page,"设计变量");
    auto* scenario=choices(ctx.doc,"scenarios",config["scenarioId"].toInt(ctx.scenario));
    auto* objective=new QComboBox;objective->addItems(spatialObjectives());objective->setObjectName("mxSpatialObjective");
    objective->setCurrentIndex(config["objectiveIndex"].toInt(6));
    auto* method=new QComboBox;method->addItem("单纯形法","NelderMead");method->addItem("坐标搜索","Coordinate");
    choose(method,config["algorithm"].toString());
    auto* count=integer(config["maxIterations"].toInt(32),1,500);count->setObjectName("mxStudyIterations");
    auto* tol=number(config["functionTolerance"].toDouble(.00001));
    auto* warm=new QCheckBox("初始采样");warm->setChecked(config["warmStartFromDoe"].toBool(true));
    auto* samples=integer(config["doeSampleCount"].toInt(12),2,200);
    auto* seed=integer(config["randomSeed"].toInt(2026),0,1000000);
    auto* step=number(config["sensitivityPerturbRatio"].toDouble(.02)*100.);
    auto* add=new QPushButton("添加变量");auto* remove=new QPushButton("删除所选");
    auto* list=new QTableWidget(0,7);
    list->setObjectName("mxStudyVariables");list->setHorizontalHeaderLabels({"变量","对象","方向","下限 (mm)","当前 (mm)","上限 (mm)","联动对象"});
    list->setSelectionBehavior(QAbstractItemView::SelectRows);list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);list->horizontalHeader()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
    list->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight()+8);
    auto* setting=new QFormLayout;setting->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    setting->addRow("求解方案",scenario);setting->addRow("优化目标",objective);
    setting->addRow("搜索方法",row({method,new QLabel("最大迭代次数"),count,new QLabel("目标值容差"),tol}));
    setting->addRow("初始参数",row({warm,samples,new QLabel("随机种子"),seed,new QLabel("扰动比例 (%)"),step}));
    samples->setSuffix(" 组");
    samples->setToolTip("保留试验设计的样本数。寻优按此数分层采样，最多取 12 组初值。");
    layout->addLayout(setting);layout->addSpacing(8);
    list->horizontalHeaderItem(0)->setToolTip("勾选参与寻优的位置分量。");
    auto* actions=new QHBoxLayout;actions->addStretch();
    actions->addWidget(add);actions->addWidget(remove);layout->addLayout(actions);layout->addWidget(list,1);
    auto* constraints=new QWidget;tabs->addTab(constraints,"目标与约束");
    auto* fields=new QFormLayout(constraints);
    fields->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    fields->setVerticalSpacing(MxFunctions::UiMetrics::rowGap());
    auto* sensor=choices(ctx.doc,"sensors",config["sensorId"].toInt(-1));
    auto* unit=new QLabel;
    auto* limit=new QCheckBox("限制测量范围");limit->setChecked(config["boundSensor"].toBool());
    auto* low=number(config["sensorMin"].toDouble());auto* high=number(config["sensorMax"].toDouble(20));
    fields->addRow("测量",row({sensor,limit,low,new QLabel("至"),high,unit}));
    auto* trans=new QCheckBox("检查传动角");trans->setChecked(config["enableTransmissionCheck"].toBool());
    auto* angle=number(config["minAllowedTransmissionDeg"].toDouble(30));
    auto* sigma=number(config["minAllowedSingularValue"].toDouble(.12));
    auto* weight=number(config["weightTransmission"].toDouble());
    auto* ja=choices(ctx.doc,"joints",config["couplerJointAId"].toInt(1));
    auto* jb=choices(ctx.doc,"joints",config["sharedJointBId"].toInt(2));
    auto* jo=choices(ctx.doc,"joints",config["followerPivotJointO4Id"].toInt(3));
    fields->addRow("传动条件",row({trans,new QLabel("下限 (°)"),angle,new QLabel("最小奇异值"),sigma,new QLabel("权重"),weight}));
    fields->addRow("传动铰点",row({new QLabel("A"),ja,new QLabel("B"),jb,new QLabel("O4"),jo}));
    auto* track=new QComboBox;
    QMap<QString,QMap<int,QString>> variableNames;
    variableNames["joints"]=MxMateJoints::objectLabels(ctx.doc.collection("joints"),"运动副");
    variableNames["markers"]=MxMateJoints::objectLabels(ctx.doc.collection("markers"),"标记点");
    variableNames["bodies"]=MxMateJoints::objectLabels(ctx.doc.collection("bodies"),"运动体");
    for(const auto* group:{"markers","joints","bodies"})for(auto item:ctx.doc.collection(group)) {
        auto o=item.toObject();if(!o["enabled"].toBool(true))continue;
        const QString g=group;
        if(g=="bodies" && o["isFixed"].toBool())continue;
        const auto label=g=="markers"?"标记点":g=="joints"?"铰点":"质心";
        const int id=o["id"].toInt();
        track->addItem(QString(label)+" · "+variableNames.value(g).value(id),g+"/"+QString::number(id));
    }
    for(auto pair:QVector<QPair<QString,QString>>{{"bodies","trackedBodyId"},{"joints","trackedJointId"},{"markers","targetMarkerId"}})
        choose(track,pair.first+"/"+QString::number(config[pair.second].toInt(-1)));
    auto* ref=choices(ctx.doc,"bodies",config["referenceBodyId"].toInt(-1),true);
    auto* fit=new QCheckBox("拟合目标轨迹");fit->setChecked(config["enableTrajectoryFit"].toBool());
    auto* importTarget=new QPushButton("导入轨迹 CSV…");importTarget->setObjectName("mxStudyLoadTargets");
    importTarget->setToolTip("支持 x,y,z 等进度坐标或 progress,x,y,z，单位 mm。\n也可导入完整求解的世界系九列点轨迹，按导出起止时间换算进度。");
    auto* pointCount=new QLabel;
    auto* rmse=number(config["maxAllowedPosRmseMm"].toDouble(-1));
    rmse->setToolTip("小于零时只统计误差。");
    auto* trackWeight=number(config["weightTrajectory"].toDouble());
    fields->addRow("跟踪位置",row({track,new QLabel("参考系"),ref,importTarget,pointCount}));
    fields->addRow("轨迹条件",row({fit,new QLabel("均方根误差上限 (mm)"),rmse,new QLabel("权重"),trackWeight}));
    const auto center=config["obstacleCenter"].toObject();
    auto* avoid=new QCheckBox("禁入球");avoid->setChecked(config["avoidSphere"].toBool());
    auto* x=number(center["x"].toDouble());auto* y=number(center["y"].toDouble());auto* z=number(center["z"].toDouble());
    auto* radius=number(config["exclusionRadiusMm"].toDouble(10));
    fields->addRow("避障 (mm)",row({avoid,new QLabel("X"),x,new QLabel("Y"),y,new QLabel("Z"),z,new QLabel("半径"),radius}));
    auto* verifyAct=new QCheckBox("核对作动能力");verifyAct->setChecked(config["enableActuatorCapability"].toBool());
    auto* kind=new QComboBox;
    for(auto item:QVector<QPair<QString,QString>>{{"驱动","drives"},{"液压缸","hydraulicCylinders"},{"液压马达","hydraulicMotors"},{"电液作动器","ehaActuators"},{"机电作动器","emaActuators"}})
        kind->addItem(item.first,item.second);
    choose(kind,config["actuatorKind"].toString());
    auto* first=new QComboBox;auto* second=new QComboBox;
    auto* effort=number(config["ratedEffort"].toDouble(1000));
    auto* power=number(config["ratedPowerW"].toDouble(1000));auto* travel=number(config["maxStroke"].toDouble(180));
    auto* margin=number(config["minMargin"].toDouble(0));
    auto* jam=new QCheckBox("单侧卡滞");jam->setChecked(config["degraded"].toBool());
    auto* jamLoad=number(config["jamLoad"].toDouble());
    auto* effortTitle=new QLabel;auto* travelTitle=new QLabel;auto* jamTitle=new QLabel;
    fields->addRow("作动器",row({verifyAct,kind,new QLabel("主"),first,new QLabel("副"),second}));
    fields->addRow("额定值",row({effortTitle,effort,new QLabel("功率 (W)"),power,travelTitle,travel}));
    fields->addRow("余量条件",row({new QLabel("最小余量 (%)"),margin,jam,jamTitle,jamLoad}));
    auto* save=f.button("保存设置");
    auto* baseline=f.button("计算初值");auto* run=f.button("开始寻优");
    auto* review=f.button("复算选中项");auto* accept=f.button("写回候选");auto* csv=f.button("导出 CSV");
    run->setToolTip("勾选变量，设置目标与约束后开始寻优。复算并写回后才更改机构位置。");
    review->setToolTip("可在逐次评估中改选候选方案，写回前须复算。");
    accept->setToolTip("将复算通过的候选位置写回机构并更新关联装配。");
    for(auto* button:{save,baseline,run,review,accept,csv})
        button->setMinimumHeight(MxFunctions::UiMetrics::controlHeight());
    for(auto* combo:tabs->findChildren<QComboBox*>())
        combo->setMinimumHeight(MxFunctions::UiMetrics::controlHeight());
    review->setEnabled(false);accept->setEnabled(false);csv->setEnabled(false);
    auto applyLimits=[&]{
        unit->setText(sensorUnit(ctx.doc,sensor->currentIndex()<0?-1:sensor->currentData().toInt()));
        for(auto* w:{low,high})w->setEnabled(limit->isChecked());
        bool controls=trans->isChecked();
        for(auto* w:{sigma,angle,weight})w->setEnabled(controls);
        for(auto* w:{ja,jb,jo})w->setEnabled(controls || objective->currentIndex()==3);
        for(auto* w:{x,y,z,radius})w->setEnabled(avoid->isChecked());
        for(auto* w:{rmse,trackWeight})w->setEnabled(fit->isChecked());
        for(auto* w:{first,kind})w->setEnabled(verifyAct->isChecked() || objective->currentIndex()==2);
        second->setEnabled(verifyAct->isChecked());
        for(auto* w:{power,effort,travel,margin})w->setEnabled(verifyAct->isChecked());
        jam->setEnabled(verifyAct->isChecked());jamLoad->setEnabled(verifyAct->isChecked() && jam->isChecked());
        const auto group=kind->currentData().toString();
        const bool rotating=group=="hydraulicMotors" || (group=="drives" &&
            ctx.doc.entity(group,first->currentData().toInt())["motionType"]=="Rotation");
        effortTitle->setText(rotating?"力矩 (N·m)":"力 (N)");
        travelTitle->setText(rotating?"转角 (°)":"行程 (mm)");
        jamTitle->setText(rotating?"卡滞力矩 (N·m)":"卡滞力 (N)");
        pointCount->setText(QString("%1 点").arg(targets.size()));
        const bool needsWorld=worldOnly && (fit->isChecked() || objective->currentIndex()==4);
        ref->setEnabled(!needsWorld || ref->currentData().toInt()!=-1);
        ref->setToolTip(needsWorld?"九列点轨迹按世界坐标系拟合。如需随体参考系，请导入相应的三列或四列坐标。":"");
        samples->setEnabled(warm->isChecked());seed->setEnabled(warm->isChecked());
        warm->setText(warm->isChecked()?QString("初始采样 · 取 %1 组").arg(std::min(12,samples->value())):"初始采样");
    };
    auto actuators=[&]{
        QSignalBlocker a(first),b(second);
        first->clear();second->clear();second->addItem("无",-1);
        const auto devices=ctx.doc.collection(kind->currentData().toString());
        const auto names=MxMateJoints::objectLabels(devices,"作动器");
        for(auto v:devices){
            auto o=v.toObject();if(!o["enabled"].toBool(true))continue;
            for(auto* c:{first,second})c->addItem(names.value(o["id"].toInt()),o["id"].toInt());
        }
        choose(first,config["primaryActuator"].toInt(-1));choose(second,config["secondaryActuator"].toInt(-1));
        applyLimits();
    };
    actuators();
    auto mark=[&]{
        changed=true;verified=false;review->setEnabled(false);accept->setEnabled(false);
        if(tabs->count()>2)tabs->setTabText(2,showingInitial?"历史初值":"历史方案");
        f.status->setText(tabs->count()>2?"设置已修改。原结果仅供查看，请重新寻优。":"设置已修改。");
        applyLimits();
    };
    auto connectChange=[&](QComboBox* c){
        QObject::connect(c,qOverload<int>(&QComboBox::currentIndexChanged),&f.dialog,mark);
    };
    QSet<QString> joints,shared;
    for(const auto& name:variableNames.value("joints"))joints.insert(name);
    for(const auto& name:variableNames.value("markers"))if(joints.contains(name))shared.insert(name);
    auto variables=[&](QJsonObject o) {
        QSignalBlocker guard(list);
        const int i=list->rowCount();list->insertRow(i);
        auto* object=new QComboBox;object->setObjectName("mxStudyJoint");
        for(auto group:{"joints","markers"})for(auto v:ctx.doc.collection(group)){
            auto entity=v.toObject();if(!entity["enabled"].toBool(true))continue;
            const int key=entity["id"].toInt();
            QString title=variableNames.value(group).value(key);
            if(shared.contains(title))title+=QString(group)=="markers"?"（标记点）":"（运动副）";
            object->addItem(title,QString(group)+"/"+QString::number(key));
        }
        QString group=o["collection"].toString("joints");
        int id=o["entityId"].toInt(-1);
        if(id>=0)object->setCurrentIndex(object->findData(group+"/"+QString::number(id)));
        else if(object->count())object->setCurrentIndex(i%object->count());
        auto* axis=new QComboBox;axis->addItems({"X","Y","Z"});
        axis->setCurrentText(o["fieldPath"].toString("origin.x").right(1).toUpper());
        auto* label=new QTableWidgetItem(MxMateJoints::cleanLabel(o["name"].toString(),object->currentText()+" "+axis->currentText()));
        label->setToolTip(list->horizontalHeaderItem(0)->toolTip());
        label->setFlags(label->flags()&~Qt::ItemIsEditable);
        if(label->text().trimmed().isEmpty())label->setText(object->currentText()+" "+axis->currentText());
        label->setData(Qt::UserRole,o);
        label->setCheckState(o["enabled"].toBool(true)?Qt::Checked:Qt::Unchecked);
        auto* lo=number(0);auto* hi=number(0);auto* orig=new QLabel;orig->setAlignment(Qt::AlignCenter);
        auto* link=new QComboBox;
        for(auto* combo:{object,axis,link})combo->setMinimumHeight(MxFunctions::UiMetrics::controlHeight());
        list->setItem(i,0,label);list->setCellWidget(i,1,object);list->setCellWidget(i,2,axis);
        list->setCellWidget(i,3,lo);list->setCellWidget(i,4,orig);list->setCellWidget(i,5,hi);list->setCellWidget(i,6,link);
        auto refresh=[&,object,lo,hi,axis,orig,link,label,o](bool firstTime){
            const auto key=object->currentData().toString();const auto kind=key.section('/',0,0);
            const auto body=key.section('/',1,1).toInt();
            const auto field=kind=="markers"?"localPosition":"origin";
            const auto v=ctx.doc.entity(kind,body)[field].toObject()[axis->currentText().toLower()];
            orig->setText(v.isDouble()?QString::number(v.toDouble(),'g',12):"引用无效");
            auto value=v.toDouble();const auto range=std::max(10.,std::abs(value)*.2);
            lo->setText(QString::number(firstTime?o["lowerBound"].toDouble(value-range):value-range,'g',12));
            hi->setText(QString::number(firstTime?o["upperBound"].toDouble(value+range):value+range,'g',12));
            QSignalBlocker hold(link);link->clear();link->addItem("无",-1);
            for(auto v:ctx.doc.collection(kind)){
                auto e=v.toObject();
                if(e["enabled"].toBool(true) && e["id"].toInt()!=body)
                    link->addItem(variableNames.value(kind).value(e["id"].toInt()),e["id"].toInt());
            }
            if(firstTime)choose(link,o["linkedEntityId"].toInt(-1));
            else label->setText(object->currentText()+" "+axis->currentText());
            if(!o["linkedTargets"].toArray().isEmpty()){
                link->addItem(QString("%1 个联动位置").arg(o["linkedTargets"].toArray().size()),-2);
                link->setCurrentIndex(link->count()-1);link->setEnabled(false);
            }
        };
        refresh(true);
        for(auto* c:{object,axis})QObject::connect(c,qOverload<int>(&QComboBox::currentIndexChanged),&f.dialog,[refresh,mark]{refresh(false);mark();});
        connectChange(link);
        for(auto* w:{lo,hi})QObject::connect(w,&QLineEdit::textChanged,&f.dialog,mark);
        list->setCurrentCell(i,0);
    };
    for(const auto& item:block["variables"].toArray())variables(item.toObject());
    if(!list->rowCount())variables({});
    QObject::connect(add,&QPushButton::clicked,&f.dialog,[&]{variables({});mark();});
    QObject::connect(remove,&QPushButton::clicked,&f.dialog,[&]{if(list->currentRow()>=0){list->removeRow(list->currentRow());mark();}});
    QObject::connect(list,&QTableWidget::itemChanged,&f.dialog,mark);
    QObject::connect(kind,qOverload<int>(&QComboBox::currentIndexChanged),&f.dialog,actuators);
    for(auto* c:{scenario,objective,method,sensor,ja,jb,jo,track,ref,kind,first,second})connectChange(c);
    for(auto* c:{fit,avoid,limit,trans,warm,verifyAct,jam})QObject::connect(c,&QCheckBox::toggled,&f.dialog,mark);
    for(auto* box:{count,samples,seed})QObject::connect(box,qOverload<int>(&QSpinBox::valueChanged),&f.dialog,mark);
    for(auto* w:{tol,step,low,high,angle,sigma,weight,rmse,trackWeight,x,y,z,radius,effort,power,travel,margin,jamLoad})
        QObject::connect(w,&QLineEdit::textChanged,&f.dialog,mark);
    QObject::connect(importTarget,&QPushButton::clicked,&f.dialog,[&]{
        const auto path=QFileDialog::getOpenFileName(&f.dialog,"导入轨迹",ctx.doc.baseDirectory,"CSV (*.csv)");
        if(path.isEmpty())return;
        QFile file(path);std::vector<PathSample> values;
        if(!file.open(QIODevice::ReadOnly)){f.status->setText(file.errorString());return;}
        bool importedWorld=false;
        const auto csvData=file.read(8*1024*1024+1);
        if(file.error()!=QFile::NoError){f.status->setText(file.errorString());return;}
        if(!parseStudyTargets(csvData,values,error,&importedWorld)){f.status->setText(error);return;}
        if(importedWorld && ref->currentData().toInt()!=-1) {
            f.status->setText("当前选择了随体参考系。请先选择世界坐标系，再导入九列点轨迹。");return;
        }
        worldOnly=importedWorld;
        targets=QJsonArray{};
        for(const auto& s:values)
            targets.append(QJsonObject{{"progress",s.seconds},{"position",QJsonObject{{"x",s.positionMm[0]},{"y",s.positionMm[1]},{"z",s.positionMm[2]}}}});
        fit->setChecked(true);mark();
        if(worldOnly)f.status->setText("已按导出起止时间换算进度。请核对跟踪位置，拟合使用世界坐标系。");
    });
    auto collect=[&](QJsonObject& settings){
        error.clear();
        if(!changed && !block["variables"].toArray().isEmpty() && config.contains("objectiveIndex")){
            settings=block;settings.remove("result");return true;
        }
        QJsonArray entries;
        auto read=[&](QLineEdit* w,const QString& u,double& v){
            if(!u.isEmpty()){
                if(parsePhysicalValue(w->text(),u,v,error))return true;
            }else {
                bool ok;v=w->text().toDouble(&ok);
                if(ok && std::isfinite(v))return true;
                error="请输入有效的无量纲数值。";
            }
            w->setFocus();w->selectAll();return false;
        };
        int nextId=0,enabled=0;
        for(int i=0;i<list->rowCount();++i)nextId=std::max(nextId,list->item(i,0)->data(Qt::UserRole).toJsonObject()["id"].toInt());
        for(int i=0;i<list->rowCount();++i){
            auto* label=list->item(i,0);auto row=label->data(Qt::UserRole).toJsonObject();
            auto key=qobject_cast<QComboBox*>(list->cellWidget(i,1))->currentData().toString();
            if(key.isEmpty()){error="设计变量的运动副或标记点已删除，请重新选择。";return false;}
            auto group=key.section('/',0,0);auto id=key.section('/',1,1).toInt();
            const auto axis=qobject_cast<QComboBox*>(list->cellWidget(i,2))->currentText().toLower();
            const auto link=qobject_cast<QComboBox*>(list->cellWidget(i,6))->currentData().toInt();
            const auto prop=group=="joints"?QString("origin"):QString("localPosition");
            double lo,hi;
            if(!read(qobject_cast<QLineEdit*>(list->cellWidget(i,3)),"mm",lo) ||
               !read(qobject_cast<QLineEdit*>(list->cellWidget(i,5)),"mm",hi))return false;
            if(lo>=hi){error=QString("第 %1 行下限应小于上限。").arg(i+1);return false;}
            if(!row.contains("id"))row["id"]=++nextId;
            if(row["name"].toString().trimmed().isEmpty() ||
               label->text()!=MxMateJoints::cleanLabel(row["name"].toString(),{}))
                row["name"]=label->text().trimmed();
            row["enabled"]=label->checkState()==Qt::Checked;
            if(row["enabled"].toBool())++enabled;
            row["collection"]=group;row["entityId"]=id;row["fieldPath"]=prop+"."+axis;
            row["lowerBound"]=lo;row["upperBound"]=hi;row["unit"]="mm";
            row["initialValue"]=ctx.doc.entity(group,id)[prop].toObject()[axis];
            if(link>=0)row["linkedEntityId"]=link;else if(link==-1)row.remove("linkedEntityId");
            entries.append(row);
        }
        if(!enabled){error="请启用至少一个设计变量。";return false;}
        auto c=config;
        c["objectiveIndex"]=objective->currentIndex();c["scenarioId"]=scenario->currentData().toInt();
        c["algorithm"]=method->currentData().toString();c["maxIterations"]=count->value();
        c["warmStartFromDoe"]=warm->isChecked();c["doeSampleCount"]=samples->value();c["randomSeed"]=seed->value();
        auto put=[&](QString k,QLineEdit* edit,QString unit=QString(),double scale=1.){
            double value;if(!read(edit,unit,value))return false;c[k]=value*scale;return true;
        };
        if(!put("functionTolerance",tol)||!put("sensitivityPerturbRatio",step,{},.01) ||
           c["functionTolerance"].toDouble()<0 || c["sensitivityPerturbRatio"].toDouble()<.005 ||
           c["sensitivityPerturbRatio"].toDouble()>.5){if(error.isEmpty())error="目标容差不能为负，扰动比例范围为 0.5% 至 50%。";return false;}
        c["sensorId"]=sensor->currentData().isValid()?sensor->currentData().toInt():-1;c["boundSensor"]=limit->isChecked();
        if(limit->isChecked() && (!put("sensorMin",low,unit->text()) || !put("sensorMax",high,unit->text())))return false;
        c["enableTransmissionCheck"]=trans->isChecked();
        c["couplerJointAId"]=ja->currentData().toInt();c["sharedJointBId"]=jb->currentData().toInt();c["followerPivotJointO4Id"]=jo->currentData().toInt();
        if(trans->isChecked() && (!put("minAllowedTransmissionDeg",angle,"°") || !put("minAllowedSingularValue",sigma) || !put("weightTransmission",weight)))return false;
        c["enableTrajectoryFit"]=fit->isChecked();c["targetTrajectory"]=targets;
        if(worldOnly)c["targetWorldOnly"]=true;
        else c.remove("targetWorldOnly");
        const auto key=track->currentData().toString();
        for(auto pair:QVector<QPair<QString,QString>>{{"bodies","trackedBodyId"},{"joints","trackedJointId"},{"markers","targetMarkerId"}})
            c[pair.second]=key.startsWith(pair.first+"/")?key.section('/',1,1).toInt():-1;
        c["referenceBodyId"]=ref->currentData().toInt();
        if(worldOnly && (fit->isChecked() || objective->currentIndex()==4) && ref->currentData().toInt()!=-1) {
            error="九列点轨迹只能在世界坐标系下拟合。请更改参考系。";return false;
        }
        if(fit->isChecked() && (!put("maxAllowedPosRmseMm",rmse,"mm") || !put("weightTrajectory",trackWeight)))return false;
        c["avoidSphere"]=avoid->isChecked();
        if(avoid->isChecked()){
            double a,b,d;if(!read(x,"mm",a)||!read(y,"mm",b)||!read(z,"mm",d)||!put("exclusionRadiusMm",radius,"mm"))return false;
            c["obstacleCenter"]=QJsonObject{{"x",a},{"y",b},{"z",d}};
        }
        c["enableActuatorCapability"]=verifyAct->isChecked();c["actuatorKind"]=kind->currentData().toString();
        c["primaryActuator"]=first->currentIndex()<0?-1:first->currentData().toInt();
        c["secondaryActuator"]=second->currentData().toInt();
        if(verifyAct->isChecked()){
            const bool rot=travelTitle->text().contains("°");c["degraded"]=jam->isChecked();
            if(!put("ratedEffort",effort,rot?"N·m":"N") || !put("maxStroke",travel,rot?"°":"mm") ||
               !put("ratedPowerW",power,"W") || !put("minMargin",margin) || !put("jamLoad",jamLoad,rot?"N·m":"N"))return false;
        }
        settings=block;settings.remove("result");settings["config"]=c;settings["variables"]=entries;
        return true;
    };
    QTableWidget* trials=nullptr;
    int selected=-1;
    QVector<double> reviewedValues;
    SpatialMetrics reviewed;
    auto fresh=[&]{
        return have && !changed && !result.cancelled && !result.applied && studyMatches(result,ctx.doc,block);
    };
    auto resetResultPages=[&]{
        if(trials)QObject::disconnect(trials,nullptr,&f.dialog,nullptr);
        while(tabs->count()>2){auto* widget=tabs->widget(2);tabs->removeTab(2);delete widget;}
        trials=nullptr;verified=false;selected=-1;
        review->setEnabled(false);accept->setEnabled(false);csv->setEnabled(false);
    };
    auto showInitial=[&](const SpatialResult& preview,const QJsonObject& settings){
        resetResultPages();showingInitial=true;
        const bool stale=!studyMatches(preview,ctx.doc,settings);
        tabs->addTab(optimizationComparison(preview,tabs,settings,stale,true),stale?"历史初值":"初值评估");
        tabs->setCurrentIndex(2);
        f.status->setText("已评估原方案，尚无候选。");
    };
    auto showResult=[&]{
        if(result.evaluations==1){showInitial(result,block);return;}
        resetResultPages();showingInitial=false;
        const bool stale=!studyMatches(result,ctx.doc,block);
        tabs->addTab(optimizationComparison(result,tabs,block,stale),stale?"历史方案":"方案对比");
        auto* records=optimizationTrials(result,tabs);
        tabs->addTab(records,"逐次评估");
        if(!result.candidate.matchedPath.empty())tabs->addTab(pathTab(result,tabs),"三维轨迹");
        trials=qobject_cast<QTableWidget*>(records);
        if(!trials)trials=records->findChild<QTableWidget*>("mxOptTrials");
        bool valid=fresh();
        if(trials){
            for(int i=0;i<result.trials.size();++i){
                auto o=result.trials.at(i).toObject();auto values=o["values"].toArray();
                bool match=values.size()==result.values.size();
                for(int k=0;k<values.size() && match;++k)match=values.at(k).toDouble()==result.values[k];
                if(match && o["calculated"].toBool()){selected=i;break;}
            }
            if(selected>=0)trials->selectRow(selected);
            QObject::connect(trials,&QTableWidget::currentCellChanged,&f.dialog,[&,valid](int i,int,int,int){
                if(selected==i)return;
                selected=i;verified=false;accept->setEnabled(false);
                if(!valid || changed || i<0 || i>=result.trials.size()){
                    review->setEnabled(false);
                    if(changed)f.status->setText("设置已修改。原结果仅供查看，请重新寻优。");
                    return;
                }
                auto item=result.trials.at(i).toObject();
                review->setEnabled(item["calculated"].toBool() && item["feasible"].toBool());
                f.status->setText(QString("第 %1 组    %2").arg(i+1).arg(item["feasible"].toBool()?"满足约束，写回前请复算。":item["issue"].toString()));
            });
        }
        review->setEnabled(valid && selected>=0 && result.candidate.feasible);
        accept->setEnabled(false);csv->setEnabled(true);
        if(stale)f.status->setText("历史结果。模型、装配或条件与计算时不同，请重新寻优后再写回。");
        else if(result.applied)f.status->setText("候选位置已写回。原方案与候选方案的对比数据已保存。");
        else if(result.cancelled)f.status->setText("寻优已停止。记录仅供查看，请重新寻优后再写回。");
        else f.status->setText(result.candidate.feasible?"已选中最优可行项，写回前请复算。":"未找到可行候选。请检查约束及变量范围。");
        tabs->setCurrentIndex(2);
    };
    auto refreshDocument=[&]{
        syncRecordToDocument(ctx.model,ctx.rec);ctx.doc=ctx.rec.extDoc;
    };
    auto saveBlock=[&](QJsonObject settings,const SpatialResult* values){
        setStudy(ctx.doc,settings,values);
        ctx.commit(values?"保存空间寻优结果":"保存空间寻优设置");
        refreshDocument();
        block=ctx.doc.root["motionData"].toObject()["designOptimization"].toObject();
        config=block["config"].toObject();changed=false;
    };
    QObject::connect(save,&QPushButton::clicked,&f.dialog,[&]{
        QJsonObject settings;
        if(!collect(settings)){f.status->setText(error);return;}
        refreshDocument();saveBlock(settings,have?&result:nullptr);
        if(have)showResult();else f.status->setText("已保存寻优条件。");
    });
    auto calc=[&](int mode){
        QJsonObject settings;
        if(!collect(settings)){f.status->setText(error);return;}
        refreshDocument();
        if(mode==2 && (!fresh() || selected<0 || selected>=result.trials.size())){
            accept->setEnabled(false);review->setEnabled(false);f.status->setText("模型或设置已变更，请重新寻优。");return;
        }
        NativeMotionInput base;
        if(!prepareBaseNativeMotion(ctx.model,ctx.rec,scenario->currentData().toInt(),base,error)){
            f.status->setText(error);return;
        }
        verified=false;accept->setEnabled(false);
        if(mode==2){
            reviewedValues.clear();
            for(auto n:result.trials.at(selected).toObject()["values"].toArray())reviewedValues<<n.toDouble();
            const auto expected=result.trials.at(selected).toObject()["objective"];
            const auto ok=background(&f.dialog,"按候选位置复算全程…",[&](auto& stop,auto& percent){
                percent=10;return spatialVerify(base,settings,reviewedValues,reviewed,error,stop);
            });
            if(!ok){f.status->setText(error.isEmpty()?"已取消复算。":error);return;}
            const auto tolerance=1.e-6*std::max(1.,std::abs(reviewed.objective));
            if(!expected.isDouble() || std::abs(expected.toDouble()-reviewed.objective)>tolerance){
                f.status->setText("复算与所选记录不一致，请重新寻优。");return;
            }
            verified=true;accept->setEnabled(true);
            f.status->setText(QString("第 %1 组复算通过，目标值 %2。写回将更新所选位置和关联装配。")
                              .arg(selected+1).arg(reviewed.objective,0,'g',9));return;
        }
        SpatialResult found;
        const bool ok=background(&f.dialog,mode?"计算候选位置及约束…":"计算当前方案…",[&](auto& stop,auto& progress){
            return spatialSearch(base,settings,found,error,stop,progress,mode==0);
        });
        if(!ok){f.status->setText(error.isEmpty()?"计算已中止，保留上一次结果。":error);return;}
        refreshDocument();
        if(!studyMatches(found,ctx.doc,settings)){
            f.status->setText("计算期间模型或装配已改变。请核对当前设置后重新计算。");return;
        }
        // 初值仅在面板内预览。保存设置时仍保留上次真正的寻优记录。
        if(!mode){showInitial(found,settings);return;}
        have=true;result=std::move(found);
        saveBlock(settings,&result);
        showResult();
    };
    QObject::connect(baseline,&QPushButton::clicked,&f.dialog,[&]{calc(0);});
    QObject::connect(run,&QPushButton::clicked,&f.dialog,[&]{calc(1);});
    QObject::connect(review,&QPushButton::clicked,&f.dialog,[&]{calc(2);});
    QObject::connect(accept,&QPushButton::clicked,&f.dialog,[&]{
        refreshDocument();
        if(!verified || !reviewed.feasible || !fresh()){
            accept->setEnabled(false);f.status->setText("模型或设置已变更，不能直接写回。");return;
        }
        auto candidate=ctx.doc;
        // 写回仅使用刚刚实际复算过的当前变量，历史记录中的对象编号不参与定位。
        QJsonArray active;
        for(auto v:block["variables"].toArray())if(v.toObject()["enabled"].toBool(true))active.append(v);
        if(!applySpatialValues(candidate,active,reviewedValues,error)){
            f.status->setText(error);return;
        }
        result.values=reviewedValues;result.candidate=reviewed;result.applied=true;
        result.modelHash=studyModelHash(candidate);
        setStudy(candidate,block,&result);
        ctx.doc=std::move(candidate);ctx.commit("空间寻优写回位置与装配");
        f.dialog.accept();
    });
    QObject::connect(csv,&QPushButton::clicked,&f.dialog,[&]{
        const auto path=QFileDialog::getSaveFileName(&f.dialog,"导出寻优记录","寻优记录.csv","CSV (*.csv)");
        if(path.isEmpty())return;
        if(!result.writeCsv(path,error))f.status->setText(error);
        else f.status->setText("已保存变量、约束、迭代及逐点结果。");
    });
    if(have)showResult();
    else if(block.contains("result"))f.status->setText("无法读取上次寻优结果。请核对变量和目标后重新寻优。");
    else f.status->setText("暂无寻优结果。");
    f.dialog.exec();
}
}
