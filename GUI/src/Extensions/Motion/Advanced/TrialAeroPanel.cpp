#pragma execution_character_set("utf-8")
#include "TrialPanels.h"
#include "TrialPropertyDock.h"
#include "TrialMateOverlay.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QApplication>
#include <QMouseEvent>
#include <QPointer>
#include <QCryptographicHash>
#include "TrialAssemblyMap.h"
#include "TrialAssemblyNames.h"
#include "NativeAerodynamics.h"
#include "NativeAeroPolar.h"
#include "NativePhysicalInput.h"
#include "MotionMeasurementPanels.h"
#include "MxMeasurementSurface.h"
#include <QTextStream>
#include <QSignalBlocker>
#include <array>
#include <cmath>

namespace MxMotionExt {
namespace Trial {
namespace {
QString numberText(double v){return QString::number(v,'g',15);}
struct Triple {
    QWidget* group;
    std::array<QLineEdit*,3> parts;
    Triple(PropertyDock* owner,const QString& key,const QJsonObject& v,const QString& tip) {
        for(int i=0;i<3;++i){
            parts[i]=number(v[QString("xyz").mid(i,1)].toDouble());
            parts[i]->setObjectName(key+QString("XYZ").mid(i,1));
            parts[i]->setPlaceholderText(QString("XYZ").mid(i,1));
            const QString name=tip+" · "+QString("XYZ").mid(i,1);
            parts[i]->setAccessibleName(name);parts[i]->setToolTip(name);
            parts[i]->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        }
        group=owner->line({parts[0],parts[1],parts[2]},true);
    }
    bool get(const QString& unit,QJsonObject& p,QString& error) const {
        for(int i=0;i<3;++i){
            double x;
            if(!parsePhysicalValue(parts[i]->text(),unit,x,error)){
                parts[i]->setFocus();parts[i]->selectAll();return false;
            }
            p[QString("xyz").mid(i,1)]=x;
        }
        return true;
    }
};
using View=mxr::CCSMRendWidget;
struct Source {
    MxGeo::MxAssemblyDocument assembly;
    QString error;
};
QVector3D xyz(const QJsonObject& o) {
    return {float(o["x"].toDouble()),float(o["y"].toDouble()),float(o["z"].toDouble())};
}

class AeroPanel final : public PropertyDock {
    Model* model;
    QPointer<View> view;
    QPointer<MateOverlay> overlay;
    const NativeMotionDocument doc;
    const int initial;
    const QJsonObject original,cfg;
    const QString path;
    NativeMotionDocument bound;
    std::shared_ptr<Source> source;
    QMap<int,int> partMap;
    QJsonObject face;
    int faceBody;
    bool loading=false,pressed=false,committing=false;
    QPoint pressPoint,hoverPoint;
    QTimer hover;
    Triple wind,point,normal;
    QComboBox *body,*areaMode,*mode;
    QLineEdit *area,*scale,*density,*cl,*cd;
    QTableWidget* table;
    QPushButton *pick,*apply,*remove;
    QCheckBox* reverse;
    QLabel *status,*summary;
    Fold *reference,*coefficients,*result;
    QWidget *faceLine,*bar;

    bool plane()const {return areaMode->currentIndex()==1;}
    bool current() const {
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        return vm && vm->getModelData()==model && vm->getPreRenderWidget()==view &&
               !MotionPanelHub::instance()->isImportingMotionJson();
    }
    void report(const QString& text,bool bad=false) {
        status->setStyleSheet(bad?"color:#b53726;":"");
        status->setText(text);status->setToolTip(text);
        result->setRowVisible(status,!text.isEmpty());
        result->refreshLayout();
    }
    bool fail(const QString& text) {
        report(text,true);result->setExpanded(true);reveal(status);return false;
    }
    void notice(){
        report(initial>=0 && original["loadType"]!="Aerodynamic"?
            "确定后原载荷将改为气动力，原压力、幅值函数和速度曲线将移除。":"");
    }
    void stopHover(){
        hover.stop();
        if(overlay)overlay->clear(2);
    }
    void stopPick(){
        pressed=false;stopHover();pick->setChecked(false);
    }
    void hideEvent(QHideEvent* e) override {
        stopPick();if(overlay)overlay->hide();
        QWidget::hideEvent(e);
    }
    void showEvent(QShowEvent* e) override {
        QWidget::showEvent(e);
        if(plane())preview();
    }
    void loadSource(){
        if(loading || source)return;
        loading=true;
        auto* watcher=new QFutureWatcher<std::shared_ptr<Source>>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher]{
            source=watcher->result();watcher->deleteLater();loading=false;
            if(!current())return;
            if(source->error.isEmpty()){
                bound=doc;partMap=sourcePartMap(model,doc);
                sourceBindings(model,bound,source->assembly,source->error);
            }
            if(plane())preview();
        });
        watcher->setFuture(QtConcurrent::run([file=path,snapshot=doc]{
            auto data=std::make_shared<Source>();
            if(!data->assembly.load(file,snapshot,data->error) && data->error.isEmpty())
                data->error="无法读取装配，请检查 STEP 文件。";
            return data;
        }));
    }
    bool resolve(QJsonObject& load,const QJsonObject& ref,int bodyId,QString& why) const {
        if(!source || !source->error.isEmpty() || ref.isEmpty()){
            why="请先拾取已绑定到刚性运动体的平面。";return false;
        }
        if(bodyId<0 || body->findData(bodyId)<0){why="参考面所属运动体已失效，请重新拾取。";return false;}
        load["loadType"]="Aerodynamic";load["pressureFace"]=ref;load["bodyId"]=bodyId;
        load["pressureReverse"]=reverse->isChecked();
        return MxMotionCore::applyPlanarPressure(source->assembly,bound,load,why);
    }
    void preview(){
        if(overlay)overlay->clear(0);
        pick->setEnabled(false);reverse->setEnabled(false);
        apply->setEnabled(!plane());
        if(!plane())return;
        auto describe=[&](const QString& text){
            summary->setText(text);summary->setToolTip(text);
            reference->setRowVisible(summary,!text.isEmpty());reference->refreshLayout();
        };
        if(!source){describe("正在读取装配几何…");loadSource();return;}
        if(!source->error.isEmpty()){describe(source->error);return;}
        pick->setEnabled(view!=nullptr);
        if(pick->isChecked())describe("单击视口中的平面，按 Esc 保留原选择。");
        if(face.isEmpty()){
            if(!pick->isChecked())describe({});
            return;
        }
        QString why;QJsonObject load;
        if(!resolve(load,face,faceBody,why)){describe(why);return;}
        reverse->setEnabled(true);apply->setEnabled(!pick->isChecked());
        const auto p=xyz(load["actionPoint"].toObject()),n=xyz(load["direction"].toObject());
        const int slot=face["nodeId"].toInt(),idx=face["faceId"].toInt();
        if(!pick->isChecked())
            describe(QString("%1 · %2\n参考面积 %3 m²\n形心 (%4, %5, %6) mm\n升力法向 (%7, %8, %9)")
                .arg(body->itemText(body->findData(faceBody)),assemblyNames(source->assembly).value(slot,"零件"))
                .arg(load["pressureAreaMm2"].toDouble()*1.e-6,0,'g',9)
                .arg(p.x()).arg(p.y()).arg(p.z()).arg(n.x()).arg(n.y()).arg(n.z()));
        if(overlay && isVisible() && current()){
            const auto pose=source->assembly.effectiveWorldMatrix(slot),inv=pose.inverted();
            MateAnchor anchor{slot,2,idx,inv.map(p),inv.mapVector(n),FeatureKind::Plane};
            overlay->mark(0,anchor,source->assembly,pose);
        }
    }
    void selectFace(QPoint pt,bool previewOnly) {
        if(!current() || !view || !isVisible() || !pick->isChecked() || !pick->isVisible() ||
           !source || !source->error.isEmpty() || QApplication::activeModalWidget() || QApplication::activePopupWidget())return;
        int idx=-1;
        const int slot=view->rect().contains(pt)?partMap.value(placementTopologyAt(view,pt,2,idx),0):0;
        auto error=[&](const QString& reason){
            stopHover();
            if(!previewOnly){summary->setText(reason+" 按 Esc 保留原选择。");reference->refreshLayout();}
        };
        if(slot<1 || idx<1){error("未命中平面，请重选。");return;}
        int id=-1;
        for(auto it=bound.bodyPartBindings.cbegin();it!=bound.bodyPartBindings.cend();++it)
            if(it.value().contains(slot)){id=it.key();break;}
        if(id<0){error("请先将零件绑定到运动体。");return;}
        const auto& ass=source->assembly;
        QJsonObject ref{{"nodeId",slot},{"faceId",idx},{"signature",ass.featureSignature(slot,idx,false)}};
        QJsonObject draft;QString why;
        if(!resolve(draft,ref,id,why)){error(why);return;}
        if(previewOnly){
            if(overlay){
                MateAnchor anchor{slot,2,idx};anchor.kind=FeatureKind::Plane;
                overlay->mark(2,anchor,ass,ass.effectiveWorldMatrix(slot));
            }
            return;
        }
        // 仅接受校验通过的面。重选失败或按 Esc 时原绑定保持不变。
        face=ref;faceBody=id;stopPick();notice();
    }
    bool eventFilter(QObject* obj,QEvent* ev) override {
        const auto type=ev->type();
        const bool key=type==QEvent::ShortcutOverride || type==QEvent::KeyPress;
        if(!key && type!=QEvent::MouseButtonPress && type!=QEvent::MouseButtonRelease &&
           type!=QEvent::MouseButtonDblClick && type!=QEvent::MouseMove && type!=QEvent::Leave &&
           type!=QEvent::Hide)return false;
        if(type==QEvent::Hide){if(obj==pick && pick->isChecked())stopPick();return false;}
        if(!isVisible() || committing || !isEnabled() || QApplication::activeModalWidget() ||
           QApplication::activePopupWidget() || qApp->property("mxTrialPicking").toBool())return false;
        const bool inView=view && (obj==view || obj==view->getOsgWidget());
        if(key){
            auto* w=qobject_cast<QWidget*>(obj);
            if(!inView && (!w || (w!=this && !isAncestorOf(w))))return false;
            if(static_cast<QKeyEvent*>(ev)->key()!=Qt::Key_Escape || (w && table->isAncestorOf(w) && w!=table->viewport()))return false;
            ev->accept();
            if(type==QEvent::KeyPress){
                if(pick->isChecked())stopPick();
                else dismiss();
            }
            return true;
        }
        if(!inView || !pick->isChecked() || !pick->isVisible() || !current())return false;
        if(type==QEvent::Leave){stopHover();pressed=false;return false;}
        auto* m=static_cast<QMouseEvent*>(ev);
        if(m->modifiers() || (m->buttons()&(Qt::MiddleButton|Qt::RightButton))){
            stopHover();pressed=false;return false;
        }
        const auto pt=view->mapFromGlobal(m->globalPos());
        if(type==QEvent::MouseMove){
            if(!pressed && !m->buttons()){hoverPoint=pt;if(!hover.isActive())hover.start();}
            return pressed;
        }
        if(m->button()!=Qt::LeftButton)return false;
        stopHover();
        if(type==QEvent::MouseButtonDblClick)return true;
        if(type==QEvent::MouseButtonPress){
            pressPoint=pt;pressed=true;view->setFocus(Qt::MouseFocusReason);return true;
        }
        if(!pressed)return false;
        pressed=false;
        if((pt-pressPoint).manhattanLength()<QApplication::startDragDistance())selectFace(pt,false);
        return true;
    }

    void fill(const QJsonArray& data) {
        QSignalBlocker blocker(table);table->setRowCount(data.size());
        for(int i=0;i<data.size();++i)for(int k=0;k<3;++k)
            table->setItem(i,k,new QTableWidgetItem(numberText(data[i].toArray().at(k).toDouble())));
        if(!data.isEmpty())table->setCurrentCell(0,0);
        remove->setEnabled(table->currentRow()>=0);
    }
    bool readTable(QJsonArray& output) {
        if(table->rowCount()<2)return fail("请填写至少两行气动系数。");
        for(int i=0;i<table->rowCount();++i){
            QJsonArray values;
            for(int k=0;k<3;++k){
                const auto* entry=table->item(i,k);
                auto error=[&](const QString& text){
                    table->setCurrentCell(i,k);table->setFocus();
                    return fail(QString("第 %1 行%2 · %3").arg(i+1).arg(table->horizontalHeaderItem(k)->toolTip(),text));
                };
                double x;QString why;
                if(!entry || entry->text().trimmed().isEmpty())return error("请填写数值。");
                if(!parsePhysicalValue(entry->text(),k?"1":"°",x,why))return error(why);
                if(!k && (x< -90. || x>90. || (i && x<=output.last().toArray().first().toDouble())))
                    return error("攻角应在 −90° 至 90° 内严格递增。");
                if(k==2 && x<0.)return error("阻力系数不能为负。");
                values.append(x);
            }
            output.append(values);
        }
        return true;
    }
    void exportTable() {
        QJsonArray rows;
        if(!readTable(rows))return;
        QPointer<AeroPanel> guard(this);
        const auto fileName=QFileDialog::getSaveFileName(this,"保存攻角系数表","攻角系数.csv","数据表 (*.csv)");
        if(!guard || fileName.isEmpty())return;
        QSaveFile file(fileName);
        if(!file.open(QIODevice::WriteOnly)){fail(file.errorString());return;}
        QTextStream os(&file);os.setCodec("UTF-8");os.setGenerateByteOrderMark(true);os.setRealNumberPrecision(17);
        os<<QStringLiteral("攻角[deg],Cl,Cd\r\n");
        for(auto item:rows){
            auto values=item.toArray();os<<values[0].toDouble()<<','<<values[1].toDouble()<<','<<values[2].toDouble()<<"\r\n";
        }
        os.flush();if(os.status()!=QTextStream::Ok || !file.commit())fail(file.errorString());
        else notice();
    }
    void commit() {
        if(committing || pick->isChecked())return;
        if(!current()){fail("已切换模型，请在当前工程中重新打开气动力。");return;}
        auto now=measurementDocument();
        if(now.bodyPartBindings!=doc.bodyPartBindings || now.collection("bodies")!=doc.collection("bodies") ||
           (initial>=0 && now.entity("vectorForces",initial)!=original) ||
           (plane() && (now.root.value("geometryExchange")!=doc.root.value("geometryExchange") ||
                       now.root.value("assemblyOffsets")!=doc.root.value("assemblyOffsets") ||
                       now.root.value("assemblyPositions")!=doc.root.value("assemblyPositions") ||
                       now.root.value("assemblyDatums")!=doc.root.value("assemblyDatums")))){
            if(overlay)overlay->hide();
            fail("运动体、绑定、装配或原载荷已更改，请重新打开气动力。");return;
        }
        int id=initial;
        if(id<0)for(const auto* group:{"vectorForces","scalarForces","scalarTorques","threePointForces","threePointTorques"})
            id=std::max(id,nextExtendedEntityId(now,group));
        QJsonObject a=original;
        for(const auto* k:{"actionPointMode","velocityCurve","velocityCurveLaw","pressureExpression","pressureMPa","pressureAreaMm2","pressureFace","pressureReverse",
                           "cadReferences","expression","offset","magnitude","baseBodyId"})a.remove(k);
        if(initial<0){a["id"]=id;a["name"]=QString("气动力-%1").arg(id);a["enabled"]=true;}
        a["loadType"]="Aerodynamic";a["magnitudeMode"]="Constant";a["directionMode"]="BodyFixed";
        QJsonObject settings,windVelocity,location,direction;
        QString why;double x;
        auto numberField=[&](QLineEdit* field,const QString& unit,const QString& name){
            if(parsePhysicalValue(field->text(),unit,x,why))return true;
            field->setFocus();field->selectAll();return fail(name+" · "+why);
        };
        if(!numberField(density,"kg/m^3","空气密度"))return;
        settings["densityKgM3"]=x;
        if(!wind.get("m/s",windVelocity,why)){fail("来流速度 · "+why);return;}
        settings["windMS"]=windVelocity;settings["windScale"]=scale->text().trimmed();
        if(mode->currentIndex()==0){
            if(!numberField(cl,"1","升力系数"))return;
            settings["cl"]=x;
            if(!numberField(cd,"1","阻力系数"))return;
            settings["cd"]=x;
        }else{
            QJsonArray rows;if(!readTable(rows))return;
            settings["polar"]=rows;
        }
        if(plane()){
            QFile file(path);QCryptographicHash hash(QCryptographicHash::Sha256);
            if(!source || !file.open(QIODevice::ReadOnly|QIODevice::Text) || !hash.addData(&file) ||
               source->assembly.sourceHash()!=QString::fromLatin1(hash.result().toHex())){
                fail("参考几何文件已更改或不可读，请重新打开并拾取平面。");return;
            }
            a["aerodynamics"]=settings;
            if(!resolve(a,face,faceBody,why)){fail(why);return;}
        }else{
            if(body->currentIndex()<0 || body->currentData().toInt()<0){fail("请选择作用体。");return;}
            a["bodyId"]=body->currentData().toInt();a["actionBodyId"]=a["bodyId"];
            if(!point.get("mm",location,why)){fail("作用点 · "+why);return;}
            if(!normal.get("1",direction,why)){fail("升力参考法向 · "+why);return;}
            if(!numberField(area,"m^2","参考面积"))return;
            settings["referenceAreaM2"]=x;a["aerodynamics"]=settings;
            a["actionPoint"]=location;a["origin"]=location;a["direction"]=direction;
        }
        why=aerodynamicIssue(now,a);
        if(!why.isEmpty()){fail(why);return;}
        updateRow(now,"vectorForces",a);
        QPointer<AeroPanel> guard(this);
        committing=true;stopPick();if(overlay)overlay->hide();
        commitTrialEdit(model,now,"气动力");
        if(guard && isVisible())dismiss();
    }
    void switchArea() {
        stopPick();
        // 手动输入与几何绑定分别保留草稿，预览不回写手动字段。
        for(QWidget* w:std::initializer_list<QWidget*>{body,area,point.group,normal.group}){
            w->setEnabled(!plane());reference->setRowVisible(w,!plane());
        }
        reference->setRowVisible(faceLine,plane());reference->setRowVisible(summary,plane());
        faceLine->setEnabled(plane());
        preview();notice();reference->refreshLayout();
    }
    void switchMode(){
        const bool polar=mode->currentIndex()==1;
        for(auto* w:{cl,cd}){w->setEnabled(!polar);coefficients->setRowVisible(w,!polar);}
        for(QWidget* w:std::initializer_list<QWidget*>{table,bar}){
            w->setEnabled(polar);coefficients->setRowVisible(w,polar);
        }
        notice();coefficients->refreshLayout();
    }
    QComboBox* combo(const QString& name,const QString& hint){
        auto* box=new QComboBox(this);box->setObjectName(name);box->setToolTip(hint);
        connect(box,&QComboBox::currentTextChanged,box,[box,hint](const QString& text){
            box->setToolTip(text.isEmpty()?hint:text+"\n"+hint);
        });
        return box;
    }
    QLineEdit* field(const QString& name,double value,const QString& tip){
        auto* w=number(value);w->setObjectName(name);w->setToolTip(tip);return w;
    }
    QPushButton* button(const QString& name,const QString& title,const QString& tip){
        auto* b=new QPushButton(title,this);b->setObjectName(name);b->setToolTip(tip);return b;
    }
    void buildReference(){
        reference=section("作用体与参考面");
        body=combo("mxAeroBody","选择承受气动合力的刚性运动体。");
        body->addItem("请选择运动体",-1);
        const auto names=MxMateJoints::objectLabels(doc.collection("bodies"),"运动体");
        for(const auto& v:doc.collection("bodies")){
            const auto b=v.toObject();
            if(b.value("enabled").toBool(true))
                body->addItem(names.value(b["id"].toInt()),b["id"].toInt());
        }
        body->setCurrentIndex(body->findData(original.value("bodyId").toInt(-1)));
        areaMode=combo("mxAeroAreaMode","手动指定作用体、面积、作用点和法向，或从平面读取。");
        areaMode->addItems({"手动输入","拾取平面"});areaMode->setCurrentIndex(face.isEmpty()?0:1);
        pick=button("mxAeroPick","拾取平面","单击视口中已绑定的平面，按净面积、形心和外法向定义参考面。按 Esc 放弃本次拾取。");
        pick->setCheckable(true);pick->setMinimumHeight(MxFunctions::UiMetrics::controlHeight());
        reverse=new QCheckBox("反向");reverse->setObjectName("mxAeroReverse");
        reverse->setToolTip("默认按外法向定义升力参考方向。反向会改变攻角符号与正升力方向。");
        reverse->setChecked(original.value("pressureReverse").toBool());
        area=field("mxAeroArea",cfg.value("referenceAreaM2").toDouble(.1),"参考面积 (m²) 必须大于零，与升阻力系数采用同一面积定义。");
        reference->addRow("定义方式",areaMode);reference->addRow("作用体",body);
        faceLine=line({pick,reverse},true);reference->addRow(faceLine);
        summary=message(reference,"mxAeroPlaneSummary");
        reference->addRow("面积 (m²)",area);reference->addRow("作用点 (mm)",point.group);
        reference->addRow("升力法向",normal.group);
        connect(areaMode,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{switchArea();});
        connect(reverse,&QCheckBox::toggled,this,[this]{preview();});
        connect(pick,&QPushButton::toggled,this,[this](bool on){
            pressed=false;stopHover();pick->setText(on?"取消拾取":"拾取平面");preview();
        });
    }
    void buildWind(){
        auto* air=section("全局来流");
        density=field("mxAeroDensity",cfg.value("densityKgM3").toDouble(1.225),"空气密度 (kg/m³) 必须大于零。");
        scale=new QLineEdit(cfg.value("windScale").toString("1"));scale->setObjectName("mxAeroScale");
        scale->setToolTip("按无量纲时间函数缩放来流速度，再扣除作用点速度。");
        auto* formula=button("mxAeroFormula","函数…","编辑来流倍率的无量纲时间函数。");
        formula->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
        air->addRow("密度 (kg/m³)",density);air->addRow("速度 (m/s)",wind.group);
        air->addRow("来流倍率",row({scale,formula}));
        connect(formula,&QPushButton::clicked,this,[this]{
            stopPick();auto text=scale->text();auto snapshot=doc;
            QPointer<AeroPanel> guard(this);
            if(editModelFormula(this,text,"1",false,true,false,false,&snapshot) && guard)scale->setText(text);
        });
    }

    void buildCoefficients(){
        coefficients=section("升阻力系数");
        mode=combo("mxAeroMode","攻角表按度线性插值，超出表格范围时停止求解并保留已完成的结果。");
        mode->addItems({"常数","攻角系数表"});mode->setCurrentIndex(cfg["polar"].toArray().isEmpty()?0:1);
        cl=field("mxAeroCl",cfg.value("cl").toDouble(.45),"升力系数 CL 无量纲，正升力沿法向在相对来流垂面内的投影。");
        cd=field("mxAeroCd",cfg.value("cd").toDouble(.03),"阻力系数 CD 无量纲且非负，阻力顺相对来流。");
        coefficients->addRow("系数定义",mode);coefficients->addRow("升力系数",cl);coefficients->addRow("阻力系数",cd);
        table=new QTableWidget(0,3);table->setObjectName("mxAeroPolar");
        table->setHorizontalHeaderLabels({"攻角 (°)","CL","CD"});
        const QStringList tips{"攻角 (°)","升力系数 CL","阻力系数 CD"};
        for(int k=0;k<3;++k)table->horizontalHeaderItem(k)->setToolTip(tips[k]);
        table->setToolTip("攻角在 −90° 至 90° 内严格递增。CL、CD 无量纲，CD 非负。超出表格范围时停止求解。");
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        const int h=MxFunctions::UiMetrics::controlHeight();
        table->verticalHeader()->setDefaultSectionSize(h+4);table->setAlternatingRowColors(true);
        table->setFixedHeight(h+6*(h+4)+4);table->setMinimumWidth(0);
        table->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        coefficients->addRow(table);
        auto* add=button("mxAeroAdd","添加","在表尾添加一行。");
        remove=button("mxAeroRemove","移除","移除当前攻角行。");
        auto* load=button("mxAeroImport","导入…","有表头时按列名读取，攻角支持 deg 或 rad。无表头时依次填写攻角（度）、升力系数 CL、阻力系数 CD。");
        auto* save=button("mxAeroExport","导出…","以度为单位导出当前系数表，不写入模型。");
        bar=line({add,remove,load,save},true);coefficients->addRow(bar);
        fill(cfg["polar"].toArray());
        connect(table,&QTableWidget::currentCellChanged,this,[this]{remove->setEnabled(table->currentRow()>=0);});
        connect(add,&QPushButton::clicked,this,[this]{
            const int i=table->rowCount();table->insertRow(i);
            for(int k=0;k<3;++k)table->setItem(i,k,new QTableWidgetItem);
            table->setCurrentCell(i,0);table->setFocus();table->editItem(table->item(i,0));
        });
        connect(remove,&QPushButton::clicked,this,[this]{
            if(table->currentRow()>=0)table->removeRow(table->currentRow());
            remove->setEnabled(table->currentRow()>=0);
        });
        connect(load,&QPushButton::clicked,this,[this]{
            stopPick();QPointer<AeroPanel> guard(this);
            const auto fileName=QFileDialog::getOpenFileName(this,"导入攻角系数表",doc.baseDirectory,"数据表 (*.csv *.tsv)");
            if(!guard || fileName.isEmpty())return;
            QJsonArray data;QString why;
            if(!MotionOcc::readAeroPolar(fileName,data,why)){fail(why);return;}
            fill(data);notice();
        });
        connect(save,&QPushButton::clicked,this,[this]{stopPick();exportTable();});
        connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{switchMode();});
    }
public:
    AeroPanel(Context& ctx,int id,View* v):
        PropertyDock("气动力","mxAerodynamics"),model(ctx.model),view(v),doc(ctx.doc),initial(id),
        original(doc.entity("vectorForces",id)),cfg(original["aerodynamics"].toObject()),path(ctx.stepFile()),
        face(original["pressureFace"].toObject()),faceBody(original.value("bodyId").toInt(-1)),
        wind(this,"mxAeroWind",cfg.value("windMS").toObject({{"x",40.}}),"全局来流速度 (m/s)"),
        point(this,"mxAeroPoint",original["actionPoint"].toObject(),"初始装配坐标下的随体作用点 (mm)"),
        normal(this,"mxAeroNormal",original.value("direction").toObject({{"z",1.}}),"初始装配坐标下的随体参考法向，三分量不能全为零"){
        buildReference();buildWind();buildCoefficients();
        result=section("确认");
        status=message(result,"mxAeroStatus");
        apply=button("mxAeroSave","确定","校验并保存气动力，保存后可撤销。");
        auto* cancel=button("mxAeroCancel","取消","放弃本次修改并清除拾取预览。");
        result->addRow(line({cancel,apply},true));
        connect(apply,&QPushButton::clicked,this,[this]{commit();});
        connect(cancel,&QPushButton::clicked,this,[]{dismiss();});
        if(view){overlay=new MateOverlay(view);overlay->setObjectName("mxAeroPreview");}
        hover.setInterval(85);hover.setSingleShot(true);
        connect(&hover,&QTimer::timeout,this,[this]{selectFace(hoverPoint,true);});
        switchArea();switchMode();qApp->installEventFilter(this);
    }
    ~AeroPanel() override {
        qApp->removeEventFilter(this);
        delete overlay.data();
    }
};
}

void aeroPanel(Context& ctx,int initial) {
    if(initial>=0 && ctx.doc.entity("vectorForces",initial).isEmpty()){ctx.warn("所选载荷已不存在。");return;}
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    if(!vm || vm->getModelData()!=ctx.model)return;
    auto* editor=new AeroPanel(ctx,initial,vm->getPreRenderWidget());
    editor->present(false);
}
}
}
