#include "MotionTrial.h"
#include "MotionCurveTicks.h"
#include "MotionReadoutMenu.h"
#include "MotionReadoutTools.h"
#include "MotionResultIdentity.h"
#include "UiPalette.h"
#include "MotionMeasureGlyphs.h"
#include "Advanced/TrialAdvanced.h"
#include "MotionPanelHub.h"
#include "mMotionAnimationPanel.h"
#include "MotionJsonBridge.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mDockLayoutManager.h"
#include "DockWidget.h"
#include "DockAreaWidget.h"
#include <QDockWidget>
#include <QTimer>
#include <QTextStream>
#include <QPointer>
#include <QFormLayout>
#include <QUrl>
#include <QFile>
#include <QMessageBox>
#include "Engine/NativeMeasurementSignals.h"
#include <QDoubleSpinBox>
#include <map>
#include <tuple>
#include "MxMotionResultLabels.h"
#include "NativeCableReport.h"
#include "NativePhysicalInput.h"
#include "NativeMeasurementReplay.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QShortcut>
#include <QScrollBar>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPushButton>
#include <QMenu>
#include <QSaveFile>
#include <QMouseEvent>
#include <QSplitter>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include "mFramelessDialog.h"
#include <QDialogButtonBox>
#include <QSpinBox>
#include <QQuaternion>
#include <QTableView>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace MxMotionExt {

using namespace MotionOcc;
using namespace MxMotionUi;
class MonitorSession : public QObject {
public:
    int sid=-1, index=0, modelId=-1;
    bool historical=false;
    QPointer<QLabel> overlay;
    QPointer<MeasureGlyphs> glyphs;
    QPointer<QDockWidget> dock;
    // 监测表用主窗底部停靠区，函数图用工作台内的停靠区。两者叠放时先保证视口可读。
    QVector<QPointer<ads::CDockWidget>> folded;
    QPointer<ads::CDockWidget> selectedBefore;
    void fitViewport() {
        if (!dock || !dock->isVisible() || dock->isFloating()) return;
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* view=vm?vm->getPreRenderWidget():nullptr;
        if (!view || view->height() >= 7 * MxFunctions::UiMetrics::controlHeight()) return;
        auto* manager=MechMainWindow::mDockLayoutManager::getInstance();
        if (!manager) return;
        auto* curve=manager->GetDock("Curve");
        auto* output=manager->GetDock("Output");
        auto* lower=curve && curve->isVisible() ? curve : output;
        if (!lower || !lower->isVisible() || lower->window()!=dock->window() || lower->isFloating()) return;
        if (lower->mapToGlobal(QPoint()).y() < view->mapToGlobal(QPoint()).y()+view->height()-4) return;
        auto* area=lower->dockAreaWidget();
        if (!area || area->currentDockWidget()!=lower) return;
        if (folded.isEmpty()) selectedBefore=lower;
        for (auto* page:{curve,output}) {
            if (!page || page->isClosed() || page->dockAreaWidget()!=area) continue;
            if (!folded.contains(page)) folded.push_back(page);
            page->toggleView(false);
        }
    }
    void restoreViewport() {
        const auto previous=folded;
        folded.clear();
        const auto selected=selectedBefore;
        selectedBefore=nullptr;
        for (const auto& page:previous)
            if (page && page->isClosed()) page->toggleView(true);
        if (selected && !selected->isClosed()) selected->raise();
    }
    std::weak_ptr<RigidResult> source;
    std::shared_ptr<RigidResult> result;
    std::shared_ptr<NativeMotionInput> input;
    NativeMotionDocument doc;
    explicit MonitorSession(QWidget* parent):QObject(parent){}
    ~MonitorSession() override {delete overlay.data();delete glyphs.data();}
    int currentAnimationFrameIndex() const { return index; }
    const NativeMotionDocument& motionDocument() const {return doc;}
    const NativeMotionInput* lastPreparedInput() const {return input.get();}
    const RigidResult* lastSolvedResult() const {return result.get();}
    bool isHistoricalResult() const {return historical;}
    void seekAnimationFrame(int i) {seekTrialFrame(sid,i);}
    void showLabels(const QStringList& lines,const QVector<MeasureMark>& marks={}) {
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* surface=vm?vm->getPreRenderWidget():nullptr;
        if(!surface || lines.isEmpty() || !vm->getModelData() || vm->getModelData()->getModelDataID()!=modelId) {
            if(overlay) overlay->hide();
            if(glyphs)glyphs->hide();
            return;
        }
        if(!overlay || overlay->parent()!=surface) {
            delete overlay.data();
            overlay=new QLabel(surface);
            overlay->setObjectName("mxMonitorOverlay");
            overlay->setTextFormat(Qt::PlainText);
            overlay->setAttribute(Qt::WA_TransparentForMouseEvents);
            overlay->setStyleSheet("QLabel {color:#143459;background:rgba(255,255,255,224);padding:7px;border:1px solid #cbd9e7;}");
        }
        if(!glyphs || glyphs->parent()!=surface) {
            delete glyphs.data();glyphs=new MeasureGlyphs(surface);
        }
        glyphs->setProperty("forceScale",doc.root["measurementView"].toObject()["forceScale"].toDouble());
        if(input && result)glyphs->setSamples(*input,*result,index,marks);
        else glyphs->hide();
        auto labels=lines;
        if(input && result && lines.size()==marks.size()){
            const auto anchored=glyphs->property("anchoredKeys").toStringList();
            for(int i=marks.size()-1;i>=0;--i)if(anchored.contains(marks[i].key))labels.removeAt(i);
        }
        if(labels.isEmpty()){overlay->hide();return;}
        overlay->setText(labels.join("\n"));overlay->adjustSize();overlay->move(12,42);overlay->show();overlay->raise();
    }
    void commitMotionDocument(const NativeMotionDocument& updated,const QString& label) {
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        if(!vm || !vm->getModelData() || vm->getModelData()->getModelDataID()!=modelId) return;
        auto* md=vm->getModelData();
        auto& rec=mxMotionRecord(md);
        syncRecordToDocument(md,rec);
        auto next=rec.extDoc;
        next.root["measurementView"]=updated.root.value("measurementView");
        doc=next;
        commitTrialEdit(md,next,label);
    }
    void reload(int scenario) {
        if(glyphs)glyphs->clearData();
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* md=vm?vm->getModelData():nullptr;
        const auto previousResult=source.lock();
        source.reset();result.reset();input.reset();doc={};historical=false;
        if(!md){modelId=-1;sid=-1;index=0;return;}
        if(modelId!=md->getModelDataID()){modelId=md->getModelDataID();index=0;sid=-1;}
        auto& rec=mxMotionRecord(md);
        syncRecordToDocument(md,rec);
        doc=rec.extDoc;
        if(scenario<0)scenario=MotionPanelHub::instance()->defaultScenarioId();
        // 没有结果的方案保留空表。不能用其他方案的首份结果代替。
        if(scenario!=sid)index=0;
        sid=scenario;
        if(!rec.solvedResults.count(sid) || !rec.solvedInputs.count(sid)){index=0;return;}
        input=rec.solvedInputs.at(sid);
        result=rec.solvedResults.at(sid);source=result;
        if(!input || !result){result.reset();index=0;return;}
        if(previousResult!=result)index=0;
        // 停靠窗可能晚于定位创建。直接读取动画已经显示的帧，不触发播放或二次定位。
        if(auto* animation=MotionPanelHub::instance()->activeAnimationPanel()){
            const auto shown=animation->displayedFrameFor(sid);
            if(shown>=0)index=shown;
        }
        index=std::clamp(index,0,std::max(0,int(result->frames.size())-1));
        historical=result->runId.isEmpty() || trialSourceKey(input->document,sid)!=trialSourceKey(doc,sid);
        if(historical || input->document.collection("sensors")==doc.collection("sensors"))return;
        // 绑定到有限边、面的离散点只存在于求解副本。它们不是新建或修改的测量条件。
        auto definition=[](QJsonObject row){
            if(!row["surfaceRef"].toObject().isEmpty())row.remove("surfaceTriangles");
            if(!row["featureRefA"].toObject().isEmpty())row.remove("featureTrianglesA");
            return row;
        };
        auto preparedDoc=doc;
        auto data=preparedDoc.root["motionData"].toObject();
        auto sensors=data["sensors"].toArray();
        const auto before=input->document.collection("sensors");
        bool rebuild=false,unchanged=before.size()==sensors.size();
        for(int i=0;i<sensors.size();++i){
            auto row=sensors.at(i).toObject();
            const auto was=input->document.entity("sensors",row["id"].toInt());
            if(definition(was)==definition(row)){
                sensors[i]=was;
            }else{
                unchanged=false;
                if(row["enabled"].toBool(true) && (row.contains("surfaceRef") ||
                    row.contains("featureRefA") || row.contains("cadReferences")))rebuild=true;
            }
        }
        if(unchanged)return;
        data["sensors"]=sensors;
        preparedDoc.root["motionData"]=data;
        QString preparationIssue;
        if(rebuild){
            auto prepared=*input;
            prepared.document=preparedDoc;
            if(prepareAdvanced(md,prepared,preparationIssue))preparedDoc=prepared.document;
        }
        // 被动测量按已保存的原始运动状态补算，不修改求解时输入或归档快照。
        result=std::make_shared<RigidResult>(*result);
        input=std::make_shared<NativeMotionInput>(*input);
        auto& previous=input->document;
        auto& channels=result->channels;
        const auto changed=[&](int id){return previous.entity("sensors",id)!=preparedDoc.entity("sensors",id)
              || preparedDoc.entity("sensors",id).value("sensorType")=="Expression";};
        channels.erase(std::remove_if(channels.begin(),channels.end(),[&](const auto& c){
            return c.sourceType=="sensors" && changed(c.sourceId);
        }),channels.end());
        for(auto value:preparedDoc.collection("sensors")){
            const auto row=value.toObject();
            if(!changed(row["id"].toInt()) || !row["enabled"].toBool(true))continue;
            ResultChannel c;QString why;
            QVector<ResultChannel> endpoints;
            if(!preparationIssue.isEmpty() && (row.contains("surfaceRef") || row.contains("featureRefA") || row.contains("cadReferences"))){
                if(dock)dock->setToolTip(preparationIssue);
                continue;
            }
            if(replayMeasurement(preparedDoc,row,*result,c,why,&endpoints)){
                channels.push_back(std::move(c));
                for(auto& item:endpoints)channels.push_back(std::move(item));
            }else if(dock)dock->setToolTip(why);
        }
        input->document=preparedDoc;
    }
};

namespace {
using namespace MotionOcc;
enum Column { Watch, Object, Quantity, Current, Unit, Minimum, MinTime, Maximum, MaxTime, Count };
QString format(double x,int digits=9) {
    return std::isfinite(x)?QString::number(x,'g',digits):QStringLiteral("—");
}
QString quoted(QString text) {
    // 电子表格打开自定义对象名时按文本处理。
    text.replace('"',"\"\"");
    if(!text.isEmpty() && QString("=-+@\t\r").contains(text.at(0))) text.prepend('\'');
    return "\""+text+"\"";
}
QString convertedUnit(QString original) {
    static const QMap<QString,QString> si{{"mm","m"},{"N·mm","N·m"},{"N*mm","N·m"},{"mm/s","m/s"},
        {"mm/s²","m/s²"},{"mm/s^2","m/s²"},{"°","rad"},{"°/s","rad/s"},{"°/s²","rad/s²"},
        {"MPa","Pa"},{"kPa","Pa"},{"mm²","m²"},{"mm³","m³"}};
    return si.value(original,original);
}
QString sensorLabel(const QJsonObject& s) {
    const auto var=s.value("variable").toString();
    static const QMap<QString,QString> labels{
        {"Distance","两点距离"},{"RelVelocity","距离变化率"},{"RelAcceleration","距离二阶导数"},
        {"DeltaPosition","位置 B − A"},{"DeltaVelocity","速度 B − A"},{"DeltaAcceleration","加速度 B − A"},
        {"Expression","自定义测量"},{"SurfaceDistance","点面最近距"},{"PointEdgeDistance","点线最近距"},
        {"EdgeEdgeDistance","线线最近距"},{"EdgeFaceDistance","线面最近距"},{"FaceFaceDistance","面面最近距"},{"SignedPlaneDistance","有向平面距"},{"Angle","相对转角"},
        {"SwingAngle","两轴摆角"},{"JointCoordinate","单自由度坐标"},{"JointRate","单自由度速度"},{"Position","测点位置"}};
    QString label=labels.value(var,resultVariableNames().value(var,"测量值"));
    if(s.value("useMomentPoint").toBool() && var.endsWith("Torque")) label+=" · 指定取矩点";
    if(s.value("coordSystem")=="BodyFixed" && !var.startsWith("JointReaction"))
        label.replace("全局系","").append(QString(" · 体 %1 坐标系").arg(s.value("referenceBodyId").toInt()));
    return label;
}

struct Readout {
    int channel=0,component=0;
    QString key,object,quantity,unit,domain;
    double factor=1;
    int decimals=-1;
    bool actionState=false;
    QString display(double v) const {
        if(actionState) return MotionCurveTicks::stateLabel(v);
        if(decimals<0 || !std::isfinite(v)) return format(v);
        const auto value=QString::number(v,'f',decimals);
        // 只消除显示舍入产生的负零。复制原始数据和导出仍保留符号与有效位。
        return value.startsWith('-') && value.toDouble()==0. ? value.mid(1) : value;
    }
    bool preferred=false;
    mutable bool scanned=false;
    mutable int least=-1,greatest=-1;
    mutable int repeatMin=-1,repeatMax=-1;
    double value(const RigidResult* result,int frame) const {
        const double invalid=std::numeric_limits<double>::quiet_NaN();
        if(!result || frame<0 || frame>=int(result->frames.size()) || channel>=int(result->channels.size())) return invalid;
        const auto& c=result->channels[channel];
        const size_t idx=size_t(frame)*c.components;
        if(c.components<=0 || idx+c.components>c.values.size()) return invalid;
        if(component<0 && c.components==3)
            return std::hypot(c.values[idx],c.values[idx+1],c.values[idx+2])*factor;
        if(component<0 || component>=c.components) return invalid;
        return c.values[idx+component]*factor;
    }
    void extremes(const RigidResult* result,int begin,int end) const {
        if(scanned) return;
        scanned=true;
        double lo=std::numeric_limits<double>::infinity(),hi=-lo;
        for(int i=begin;i<=end;++i) {
            const double v=value(result,i);
            if(!std::isfinite(v)) continue;
            if(v<lo) {least=i;lo=v;}
            if(v>hi) {greatest=i;hi=v;}
        }
    }
};

class ReadoutModel final : public QAbstractTableModel {
public:
    explicit ReadoutModel(MonitorSession* owner,QObject* parent):QAbstractTableModel(parent),wb(owner) {}
    int columnCount(const QModelIndex& = {}) const override {return Count;}
    int rowCount(const QModelIndex& = {}) const override {return visible.size();}
    QVariant headerData(int i,Qt::Orientation o,int role) const override {
        if(o!=Qt::Horizontal) return {};
        if(role==Qt::ToolTipRole && (i==MinTime || i==MaxTime))
            return i==MinTime?QStringLiteral("最小值对应的时刻，双击单元格定位。"):QStringLiteral("最大值对应的时刻，双击单元格定位。");
        if(role!=Qt::DisplayRole) return {};
        static const QStringList headers{"关注","对象","测量量与分量","当前值","单位","最小值","时刻 / s","最大值","时刻 / s"};
        return headers.value(i);
    }
    QVariant data(const QModelIndex& idx,int role) const override {
        if(!idx.isValid() || idx.row()>=visible.size()) return {};
        const auto* r=wb->lastSolvedResult();
        if(!r) return {};
        const auto& item=rows[visible[idx.row()]];
        const int col=idx.column();
        if(role==Qt::UserRole) return item.key;
        if(role==Qt::UserRole+1 && col==Current) return item.value(r,frame);
        if(role==Qt::ToolTipRole) {
            if(col>=Minimum) return data(idx,Qt::DisplayRole).toString()+QStringLiteral("\n双击定位到对应原始帧。再次双击可依次查找相同的极值。");
            if(col==Current)return data(idx,Qt::DisplayRole).toString()+" "+item.unit+"\n"+item.object+" · "+item.quantity;
            if(col==Unit) return QStringLiteral("双击设置本行显示单位和小数位数，导出保留原精度。");
            return item.object+" · "+item.quantity+"\n"+item.key;
        }
        if(role==Qt::CheckStateRole && col==Watch) return watched.contains(item.key)?Qt::Checked:Qt::Unchecked;
        if(role==Qt::TextAlignmentRole && col>=Current) return int(Qt::AlignVCenter|(col==Unit?Qt::AlignHCenter:Qt::AlignRight));
        if(role!=Qt::DisplayRole) return {};
        if(col>=Minimum) item.extremes(r,first,last);
        switch(col) {
        case Object:return item.object;
        case Quantity:return item.quantity;
        case Current:return item.display(item.value(r,frame));
        case Unit:return item.unit;
        case Minimum:return item.display(item.value(r,item.least));
        case Maximum:return item.display(item.value(r,item.greatest));
        case MinTime:case MaxTime: {
            const int visited=col==MinTime?item.repeatMin:item.repeatMax;
            const int i=visited>=0?visited:(col==MinTime?item.least:item.greatest);
            return i>=0 && i<int(r->frames.size())?format(r->frames[i].seconds):QStringLiteral("—");
        }
        default:return {};
        }
    }
    Qt::ItemFlags flags(const QModelIndex& idx) const override {
        auto f=QAbstractTableModel::flags(idx);
        if(idx.column()==Watch) f|=Qt::ItemIsUserCheckable;
        return f;
    }
    bool setData(const QModelIndex& idx,const QVariant& check,int role) override {
        if(!idx.isValid() || idx.column()!=Watch || role!=Qt::CheckStateRole || idx.row()>=visible.size()) return false;
        auto key=rows[visible[idx.row()]].key;
        if(check.toInt()==Qt::Checked) watched.insert(key); else watched.remove(key);
        if(onlyWatched) filter();
        else emit dataChanged(idx,idx,{Qt::CheckStateRole});
        if(persist) persist();
        return true;
    }
    void setFrame(int i) {
        frame=i;
        if(!visible.isEmpty()) emit dataChanged(index(0,Current),index(rowCount()-1,Current),{Qt::DisplayRole});
    }
    void filter() {
        beginResetModel();
        rebuildVisible();
        endResetModel();
    }
    void rebuildVisible() {
        visible.clear();
        for(int i=0;i<rows.size();++i) {
            const auto& item=rows[i];
            if(onlyWatched && !watched.contains(item.key)) continue;
            if(!domain.isEmpty() && domain!=item.domain) continue;
            if(!query.isEmpty() && !(item.object+" "+item.quantity+" "+item.key).contains(query,Qt::CaseInsensitive)) continue;
            visible.append(i);
        }
    }
    void reload() {
        beginResetModel();
        rows.clear(); visible.clear(); watched.clear();
        const auto* r=wb->lastSolvedResult();
        frame=wb->currentAnimationFrameIndex(); first=0;last=r?int(r->frames.size())-1:-1;
        const auto config=wb->motionDocument().root.value("measurementView").toObject();
        for(auto v:config.value("watched").toArray()) watched.insert(v.toString());
        if(r) {
            const auto& model=wb->lastPreparedInput()->document.root.isEmpty()?wb->motionDocument():wb->lastPreparedInput()->document;
            const auto signalsForModel=MotionOcc::nativeSignalVariables(model);
            std::map<std::tuple<QString,int,QString>,const NativeSignal*> mapped;
            for(const auto& signal:signalsForModel)
                mapped.emplace(std::make_tuple(signal.kind,signal.id,signal.variable),&signal);
            for(size_t i=0;i<r->channels.size();++i) {
                const auto& c=r->channels[i];
                if(c.components<1) continue;
                const auto entity=MotionOcc::resultEntity(model,r->scenarioId,c.sourceType,c.sourceId);
                const bool sensor=c.sourceType=="sensors";
                const auto mode=entity.value("componentMode").toString("Magnitude");
                auto group=resultDomainNames().value(c.sourceType,{c.sourceType,c.sourceType});
                auto label=entity.value("name").toString(group.second+" #"+QString::number(c.sourceId));
                auto variable=sensor?sensorLabel(entity):resultVariableLabel(c.sourceType,c.variable);
                if(sensor && c.variable=="RulerPointA")variable="标尺 A 端坐标";
                if(sensor && c.variable=="RulerPointB")variable="标尺 B 端坐标";
                auto entry=mapped.find({c.sourceType,c.sourceId,c.variable});
                if(entry!=mapped.end()){
                    const auto& f=*entry->second;
                    group.second=f.group;label=f.name;variable=f.title;
                }
                for(int k=0;k<c.components+(c.components==3);++k) {
                    const bool mag=k==c.components;
                    Readout item;
                    item.channel=int(i); item.component=mag?-1:k;
                    item.actionState=c.sourceType=="actions" && c.variable=="ActionState";
                    item.domain=sensor?QStringLiteral("测量"):group.second;
                    item.key=MotionOcc::resultRowKey(r->scenarioId,c.sourceType,c.sourceId,c.variable,item.component);
                    if(c.sourceType=="actions" && wb->motionDocument().collection("scenarios").size()==1) {
                        const auto legacy=QString("actions/%1/%2/%3").arg(c.sourceId).arg(c.variable).arg(item.component);
                        if(watched.remove(legacy)) watched.insert(item.key);
                    }
                    item.object=sensor?QString("S%1 · %2").arg(c.sourceId).arg(label):label;
                    QString part;
                    if(c.components==3) part=mag?"模值":QString("XYZ").mid(k,1);
                    else if(c.components>1) part=QString::number(k+1);
                    item.quantity=part.isEmpty()?variable:variable+" · "+part;
                    item.unit=c.unit;
                    if(si) {
                        auto u=convertedUnit(c.unit);
                        if(u!=c.unit && convertPhysicalValue(1.,c.unit,u,item.factor)) item.unit=u;
                    }
                    const auto display=config.value("rowFormats").toObject().value(item.key).toObject();
                    const QString custom=display.value("unit").toString();
                    double scale=1;
                    if(!custom.isEmpty() && convertPhysicalValue(1,c.unit,custom,scale)) {
                        item.unit=custom;
                        item.factor=scale;
                    }
                    item.decimals=std::clamp(display.value("decimals").toInt(-1),-1,12);
                    item.preferred=sensor && c.variable=="SensorValue" && (part.isEmpty() || mode=="All" || (mag?mode=="Magnitude":part==mode));
                    if(item.preferred && !config.contains("watched")) watched.insert(item.key);
                    rows.append(item);
                }
            }
            std::stable_partition(rows.begin(),rows.end(),[](const auto& item){return item.preferred;});
        }
        rebuildVisible();
        endResetModel();
    }
    bool interval(double t0,double t1) {
        auto* r=wb->lastSolvedResult();
        if(!r || !std::isfinite(t0) || !std::isfinite(t1) || t0>t1) return false;
        const auto& f=r->frames;
        auto lo=std::lower_bound(f.begin(),f.end(),t0-5e-12*std::max(1.,std::abs(t0)),[](const auto& p,double t){return p.seconds<t;});
        auto hi=std::upper_bound(f.begin(),f.end(),t1+5e-12*std::max(1.,std::abs(t1)),[](double t,const auto& p){return t<p.seconds;});
        if(lo>=hi) return false;
        // 统计区间不改变行身份，保留当前曲线、选择和滚动位置。
        first=int(lo-f.begin());last=int(hi-f.begin())-1;
        for(auto& row:rows) {row.scanned=false; row.least=row.greatest=row.repeatMin=row.repeatMax=-1;}
        if(rowCount())emit dataChanged(index(0,Minimum),index(rowCount()-1,MaxTime),{Qt::DisplayRole});
        return true;
    }
    void jump(int row,bool maximum) {
        const auto* r=wb->lastSolvedResult();
        if(!r || row<0 || row>=visible.size()) return;
        const auto& item=rows[visible[row]];
        item.extremes(r,first,last);
        const int peak=maximum?item.greatest:item.least;
        if(peak<0) return;
        auto& previous=maximum?item.repeatMax:item.repeatMin;
        int target=peak;
        for(int i=previous+1;previous>=0 && i<=last;++i)
            if(item.value(r,i)==item.value(r,peak)) {target=i;break;}
        previous=target;
        const auto position=index(row,maximum?MaxTime:MinTime);
        emit dataChanged(position,position,{Qt::DisplayRole});
        
        wb->seekAnimationFrame(target);
    }
    bool writeCsv(const QString& path,QString* error,const QVector<int>* picked=nullptr,int sample=-1) const {
        const auto* r=wb->lastSolvedResult();
        auto fail=[&](const QString& message){if(error) *error=message; return false;};
        const auto& indices=picked?*picked:visible;
        const int begin=sample>=0?sample:first, end=sample>=0?sample:last;
        if(!r || indices.isEmpty() || begin<0 || end<begin || end>=int(r->frames.size())) return fail("当前没有可以导出的通道。");
        QSaveFile file(path);
        if(!file.open(QIODevice::WriteOnly)) return fail(file.errorString());
        QTextStream stream(&file);
        stream.setCodec("UTF-8");stream.setGenerateByteOrderMark(true);
        stream<<QStringLiteral("帧,时间 [s]");
        for(int i:indices) {
            const auto& item=rows[i];
            const auto unitLabel=item.unit.isEmpty()?QString():" ["+item.unit+"]";
            const auto header=item.object+" · "+item.quantity+unitLabel+" ("+item.key+")";
            stream<<','<<quoted(header);
        }
        stream<<"\r\n";
        for(int f=begin;f<=end;++f) {
            stream<<f+1<<','<<format(r->frames[f].seconds,17);
            for(int i:indices) {
                const double v=rows[i].value(r,f);
                stream<<',';
                if(std::isfinite(v)) stream<<format(v,17);
            }
            stream<<"\r\n";
        }
        stream.flush();
        if(stream.status()!=QTextStream::Ok || !file.commit()) return fail(file.errorString());
        if(error) error->clear();return true;
    }
    QVector<Readout> rows;
    QVector<int> visible;
    QSet<QString> watched;
    QString query,domain;
    int frame=0,first=0,last=-1;
    bool onlyWatched=false,si=false;
    std::function<void()> persist;
private:
    MonitorSession* wb;
};

// 右侧曲线与数值共用相同的帧、单位及选区，非等间距帧按实际时刻绘制。
// 每个像素列保留首次、极小、极大和末次样本的先后顺序；鼠标始终查找原始帧。
class ReadoutTrend final: public QWidget {
public:
    ReadoutTrend(MonitorSession* owner,ReadoutModel* data,QTableView* source)
        :wb(owner),model(data),table(source) {
        setObjectName("mxReadoutTrend");
        table->installEventFilter(this);
        syncTableFont();
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
        setToolTip("单击或拖动定位到原始帧，移动指针查看数值。");
        connect(table->selectionModel(),&QItemSelectionModel::currentRowChanged,this,[this]{resetCurve();});
        connect(model,&QAbstractTableModel::modelReset,this,[this]{resetCurve();});
        connect(model,&QAbstractItemModel::dataChanged,this,[this](const QModelIndex& a,const QModelIndex& b){
            if(a.column()<=Minimum && b.column()>=MaxTime)resetCurve();
            else if(a.column()<=Current && b.column()>=Current)update();
        });
    }
protected:
    bool eventFilter(QObject* watched,QEvent* event) override {
        if (watched==table && (event->type()==QEvent::FontChange || event->type()==QEvent::StyleChange ||
                               event->type()==QEvent::Show))
            syncTableFont();
        return QWidget::eventFilter(watched,event);
    }
    void resizeEvent(QResizeEvent*) override {resetCurve();}
    void mousePressEvent(QMouseEvent* e) override {if (e->button()==Qt::LeftButton) point(e->pos(),true);}
    void mouseMoveEvent(QMouseEvent* e) override {point(e->pos(),e->buttons().testFlag(Qt::LeftButton));}
    void leaveEvent(QEvent*) override {hover=-1;update();}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        // 同屏和详情弹窗都采用监测表的实际字体，避免继承窗口标题或默认绘图字号。
        p.setFont(tableFont());
        const auto fm=p.fontMetrics();
        const auto fg=MxFunctions::UiPalette::text();
        const auto line=MxFunctions::UiPalette::border();
        const auto accent=MxFunctions::UiPalette::selectedText();
        p.fillRect(rect(),MxFunctions::UiPalette::surface());
        p.setPen(line);p.drawRect(rect().adjusted(0,0,-1,-1));
        const auto* r=wb->lastSolvedResult();
        const int index=table->currentIndex().row();
        p.setPen(fg);
        if (!r || index<0 || index>=model->rowCount() || model->last<model->first ||
            model->last>=int(r->frames.size())) {
            p.drawText(rect(),Qt::AlignCenter,"请选择有数据的测量行");
            return;
        }
        const auto& item=model->rows[model->visible[index]];
        item.extremes(r,model->first,model->last);
        if (item.greatest<0 || item.least<0) {
            p.drawText(rect(),Qt::AlignCenter,"区间内没有足够的有效帧");
            return;
        }
        if (model->last==model->first) {
            const auto stamp=format(r->frames[model->first].seconds)+" s    "+
                item.display(item.value(r,model->first))+" "+item.unit;
            p.drawText(rect(),Qt::AlignCenter,fm.elidedText(item.object+" · "+item.quantity,Qt::ElideRight,width()-12)+"\n"+stamp);
            return;
        }
        const auto first=r->frames[model->first].seconds,last=r->frames[model->last].seconds;
        if (!(last>first)) return;
        double hi=item.value(r,item.greatest),lo=item.value(r,item.least);
        if (item.actionState) MotionCurveTicks::stateBounds(lo,hi);
        else MotionCurveTicks::expandConstant(lo,hi);
        const int row=fm.height()+2;
        const bool twoLines=height()>=6*row+8;
        const int gap=qBound(2,(height()-(twoLines?6:5)*row)/4,qMax(4,row/4));
        const int margin=2*gap;
        const int marker=hover>=model->first && hover<=model->last?hover:model->frame;
        const bool inRange=marker>=model->first && marker<=model->last;
        const auto value=inRange?item.value(r,marker):NAN;
        const auto title=item.object+" · "+item.quantity;
        const int available=width()-2*margin;
        // 窄图将读数单列一行，换帧时绘图区高度保持不变。仅在确有必要时缩短数值精度。
        const bool stacked=twoLines && available<fm.horizontalAdvance("测量对象 · 分量  -1.23456e+08 s   -1.23456789e+08 "+item.unit);
        const int budget=stacked?available:available-fm.horizontalAdvance("测量…")-margin;
        QString current="当前帧在区间外";
        if (inRange) {
            const auto t=r->frames[marker].seconds;
            current=format(t,6)+" s   "+item.display(value)+" "+item.unit;
            for (int digits=8;digits>=3 && fm.horizontalAdvance(current)>budget;--digits)
                current=format(t,qMin(6,digits))+" s   "+format(value,digits)+" "+item.unit;
        }
        const int titleWidth=stacked?available:available-fm.horizontalAdvance(current)-margin;
        p.drawText(QRect(margin,gap,titleWidth,row),Qt::AlignLeft|Qt::AlignVCenter,
                   fm.elidedText(title,Qt::ElideRight,qMax(0,titleWidth-2)));
        p.drawText(QRect(margin,gap+(stacked?row:0),available,row),Qt::AlignRight|Qt::AlignVCenter,current);
        const int top=(stacked?2:1)*row+margin+(row+1)/2;
        const auto ticks=item.actionState
            ? MotionCurveTicks::stateAxis(lo,hi,height()-top-row-margin-row/2,row+2)
            : MotionCurveTicks::vertical(lo,hi,height()-top-row-margin-row/2,2.*row);
        int gutter=0;
        for (const auto& tick:ticks) gutter=qMax(gutter,fm.horizontalAdvance(tick.label));
        gutter+=margin+gap;
        const QRectF bounds(gutter,top,width()-gutter-margin,height()-top-row-margin-row/2);
        if (bounds!=area) {
            area=bounds;
            dirty=true;
            setProperty("mxPlotRect",QVariant::fromValue(area));
        }
        if (area.width()<48 || area.height()<row+2) {area={};return;}
        for (const auto& tick:ticks) {
            const auto y=area.bottom()-tick.position*area.height();
            p.setPen(line);p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));
            p.setPen(fg);p.drawText(QRectF(gap,y-row*.5,gutter-margin,row),Qt::AlignRight|Qt::AlignVCenter,tick.label);
        }
        const auto times=MotionCurveTicks::labels(first,last,1);
        const auto& firstText=times.first();
        const auto& lastText=times.last();
        const int left=fm.horizontalAdvance(firstText)+gap,right=fm.horizontalAdvance(lastText)+gap;
        QRectF axis(gutter,area.bottom()+row/2+gap,area.width(),row);
        if (axis.width()<left+right+fm.horizontalAdvance("s")) axis.setLeft(margin);
        const bool both=axis.width()>=left+right;
        if (axis.width()>=left) p.drawText(axis,Qt::AlignLeft|Qt::AlignVCenter,firstText);
        if (both) p.drawText(axis,Qt::AlignRight|Qt::AlignVCenter,lastText);
        const auto space=axis.adjusted(left,0,both?-right:0,0);
        const QString caption=space.width()>=fm.horizontalAdvance("时间 / s")?"时间 / s":"s";
        const auto half=fm.horizontalAdvance(caption)*.5;
        if (space.width()>=2*half) {
            const auto x=std::clamp(area.center().x(),space.left()+half,space.right()-half);
            p.drawText(QRectF(x-half,axis.top(),2*half,row),Qt::AlignCenter,caption);
        }
        auto pt=[&](int i,double v) {
            return QPointF(area.left()+area.width()*MotionCurveTicks::fraction(r->frames[i].seconds,first,last),
                           area.bottom()-area.height()*MotionCurveTicks::fraction(v,lo,hi));
        };
        if (dirty) {
            path=QPainterPath();
            int column=-1,start=-1,end=-1,low=-1,high=-1;
            bool connected=false;
            auto flush=[&]{
                if (start<0) return;
                std::array<int,4> ids{start,std::min(low,high),std::max(low,high),end};
                int previous=-1;
                for (int id:ids) if(id!=previous) {
                    const auto point=pt(id,item.value(r,id));
                    if (!connected) path.moveTo(point);
                    else {
                        if (item.actionState) path.lineTo(point.x(),path.currentPosition().y());
                        path.lineTo(point);
                    }
                    previous=id;
                    connected=true;
                }
                start=-1;
            };
            for(int i=model->first;i<=model->last;++i) {
                const double v=item.value(r,i);
                if (!std::isfinite(v)) {flush();connected=false;continue;}
                const int x=int(pt(i,v).x());
                if (column!=x) flush();
                if (start<0) {start=low=high=i;column=x;}
                end=i;
                if (v<item.value(r,low)) low=i;
                if (v>item.value(r,high)) high=i;
            }
            flush();
            dirty=false;
        }
        p.setRenderHint(QPainter::Antialiasing,true);
        p.setPen(QPen(accent,1.8));
        p.drawPath(path);
        if (inRange && std::isfinite(value)) {
            const auto dot=pt(marker,value);
            p.setPen(QPen(fg,1,Qt::DashLine));
            p.drawLine(QPointF(dot.x(),area.top()),QPointF(dot.x(),area.bottom()));
            p.setPen(QPen(palette().base(),1.25));p.setBrush(accent);p.drawEllipse(dot,4.,4.);
        }
    }
private:
    QFont tableFont() const {
        // QPainter 会用绘图控件父窗的标题字体补齐未显式指定的属性，冻结表格的实际属性。
        auto font=table->font();
        font.resolve(QFont::AllPropertiesResolved);
        return font;
    }
    void syncTableFont() {
        setFont(tableFont());
        const auto fm=table->fontMetrics();
        const int row=fm.height()+2, padding=4*qMax(4,row/4);
        // 低矮工作区可用一行标题。为曲线、纵轴和时间轴分别保留字高。
        setMinimumSize(qMax(268,fm.horizontalAdvance("-8.8888e+308 s -8.8888e+308")+padding),
                       qMax(112,5*row+8));
        resetCurve();
    }
    void resetCurve() {dirty=true;hover=-1;area={};update();}
    void point(const QPoint& pos,bool seek) {
        const auto* r=wb->lastSolvedResult();
        if (area.width()<=0 || !r || model->last<=model->first || model->last>=int(r->frames.size())) return;
        if (!area.contains(pos)) {
            if(hover>=0){hover=-1;update();}
            return;
        }
        const auto& f=r->frames;
        const double t=f[model->first].seconds+std::clamp((pos.x()-area.left())/area.width(),0.,1.)*
            (f[model->last].seconds-f[model->first].seconds);
        auto it=std::lower_bound(f.begin()+model->first,f.begin()+model->last+1,t,
            [](const auto& sample,double time){return sample.seconds<time;});
        hover=std::min(model->last,int(it-f.begin()));
        if (hover>model->first && t-f[hover-1].seconds<=f[hover].seconds-t) --hover;
        if (seek && hover!=model->frame) wb->seekAnimationFrame(hover);
        update();
    }
    MonitorSession* wb;
    ReadoutModel* model;
    QTableView* table;
    QPainterPath path;
    QRectF area;
    int hover=-1;
    bool dirty=true;
};
} // namespace

class ReadoutTable final : public QTableView {
public:
    void fitQuantity() {
        if (fitting || !model() || model()->columnCount() < Count) return;
        fitting=true;
        const int minimum=qMax(142,fontMetrics().horizontalAdvance("全局系基本体反力 · Z")+20);
        int space=viewport()->width();
        for(int i=0;i<Count;++i)
            if(i!=Quantity && !isColumnHidden(i)) space-=columnWidth(i);
        auto* header=horizontalHeader();
        const auto mode=space>=minimum ? QHeaderView::Stretch : QHeaderView::Interactive;
        if(header->sectionResizeMode(Quantity)!=mode) {
            header->setSectionResizeMode(Quantity,mode);
            if(mode==QHeaderView::Interactive) setColumnWidth(Quantity,minimum);
        }
        fitting=false;
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        QTableView::resizeEvent(event);
        fitQuantity();
    }
private:
    bool fitting=false;
};

class MxMotionResultMonitor final : public QWidget {
public:
    MxMotionResultMonitor(MonitorSession* owner,QWidget* parent):QWidget(parent),wb(owner) {
        setObjectName("mxMeasurementMonitor");
        auto* layout=new QVBoxLayout(this);
        layout->setContentsMargins(8,6,8,6);layout->setSpacing(5);
        auto* tools=new QHBoxLayout;
        tools->setSpacing(6);
        domain=new QComboBox;
        domain->setObjectName("mxMonitorDomain");
        domain->setToolTip("按对象类型筛选通道。");
        domain->setMinimumWidth(85); domain->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        search=new QLineEdit;
        search->setObjectName("mxMonitorSearch");search->setClearButtonEnabled(true);
        search->setPlaceholderText("查找对象或分量");
        only=new QCheckBox("只看关注");
        only->setObjectName("mxOnlyWatched");
        auto* compact=new QCheckBox("仅当前值");
        compact->setObjectName("mxCurrentOnly");
        compact->setToolTip("隐藏极值和对应时刻，保留当前值、单位和同屏曲线。");
        labels=new QCheckBox("视口标注");
        labels->setObjectName("mxMonitorHud");
        labels->setToolTip("显示关注项。距离标尺跟随测量端点，力箭头指示受力方向。关闭后仍可查看和导出数值。");
        auto* rowFormat=new QPushButton("格式…");
        rowFormat->setObjectName("mxReadoutFormat");
        rowFormat->setToolTip("为选中行指定单位与小数位。也可以双击单位单元格。");
        auto* units=new QComboBox;
        units->setObjectName("mxMonitorUnits"); units->addItems({"工程单位","国际单位"});
        units->setToolTip("切换整表单位。已单独设置显示单位的行保留该单位。");
        auto* csv=new QPushButton("导出 CSV");
        csv->setObjectName("mxReadoutExport");
        auto* menu=new MxMotionUi::ReadoutExportMenu(csv);
        csv->setMinimumWidth(csv->fontMetrics().horizontalAdvance(csv->text())+44);
        csv->setMenu(menu);
        auto* allRows=menu->addAction("当前筛选的通道…");
        auto* chosenRows=menu->addAction("选中的行…");
        auto* sample=menu->addAction("选中行的当前帧…");
        sample->setObjectName("mxExportSelectedFrame");
        auto* exportMarks=menu->addAction("关注项与标注坐标…");
        auto* exportBend=menu->addAction("线缆弯曲检查…");
        exportBend->setObjectName("mxExportCableBend");
        exportBend->setToolTip("导出所选时间区间内全部柔性线缆的最小半径、弧长位置、坐标和检查结果。");
        chosenRows->setObjectName("mxExportSelected");
        exportMarks->setObjectName("mxExportWitnesses");
        csv->setToolTip("导出区间时程或选中行的当前帧。保留显示单位和原始数值精度。");
        auto* inlineCurve=new QCheckBox("同屏曲线");
        inlineCurve->setObjectName("mxInlineCurve");
        inlineCurve->setToolTip("在数值表旁显示当前行的曲线，竖线跟随回放时刻。");
        auto* curve=new QPushButton("详细曲线");
        curve->setObjectName("mxReadoutDetails");
        curve->setToolTip("放大查看选中通道，也可双击测量行。");
        auto* copy=new QPushButton("复制");
        copy->setToolTip("复制选中行的可见列（Ctrl+C）。");
        tools->addWidget(domain);tools->addWidget(search,1);tools->addWidget(only);tools->addWidget(compact);
        tools->addWidget(inlineCurve);tools->addWidget(units);tools->addWidget(curve);tools->addWidget(copy);tools->addWidget(csv);
        layout->addLayout(tools);
        table=new ReadoutTable;
        table->setObjectName("mxReadoutTable");
        table->setSelectionBehavior(QTableView::SelectRows);
        table->setSelectionMode(QTableView::ExtendedSelection);
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
        table->setAlternatingRowColors(true);
        table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        model=new ReadoutModel(wb,this);
        table->setModel(model);
        // 单位、关注项和检索都会重建可见行。按通道标识恢复选择，不把行号套到新对象上。
        connect(model,&QAbstractItemModel::modelAboutToBeReset,this,[this]{rememberSelection();});
        connect(model,&QAbstractItemModel::modelReset,this,[this]{restoreSelection();});
        auto* copyKeys=new QShortcut(QKeySequence::Copy,table);
        copyKeys->setContext(Qt::WidgetShortcut);
        connect(copyKeys,&QShortcut::activated,copy,&QPushButton::click);
        table->horizontalHeader()->setMinimumSectionSize(40);
        table->horizontalHeader()->setSectionResizeMode(Quantity,QHeaderView::Stretch);
        auto* split=new QSplitter(Qt::Horizontal);
        split->setChildrenCollapsible(false);
        split->addWidget(table);
        trend=new ReadoutTrend(wb,model,table);
        split->addWidget(trend);
        split->setSizes({710,385});
        trend->hide();
        layout->addWidget(split,1);
        auto toggleCurve=[this,split](bool on) {
            if (on) {
                if(!table->currentIndex().isValid() && model->rowCount()) table->selectRow(0);
            }
            trend->setVisible(on);
            if (on) {
                // 先为极值和对应时刻留足可读宽度，余下空间交给同屏曲线。
                const int available=split->width()-split->handleWidth();
                const int limit=available-trend->minimumWidth();
                int columns=table->verticalScrollBar()->sizeHint().width()+2*table->frameWidth();
                for(int c=0;c<Count;++c)if(!table->isColumnHidden(c))
                    columns+=c==Quantity?qMax(142,table->fontMetrics().horizontalAdvance("全局系基本体反力 · Z")+20)
                                      :table->columnWidth(c);
                const int width=qMin(limit,qMax(int(available*.64),columns));
                if(width>0) split->setSizes({width,available-width});
            }
        };
        // 科学计数法的指数和符号必须可读。表格较窄时保留分量名称，允许水平滚动。
        auto sizeColumns=[this](bool small) {
            const auto fm=table->fontMetrics();
            const int numeric=qMax(108,fm.horizontalAdvance("-1.23456789e-108")+16);
            const int seconds=qMax(82,fm.horizontalAdvance("0.123456789")+16);
            for(int c=0;c<Count;++c) {
                if(c==Quantity)continue;
                const int width=c==Watch?qMax(46,fm.horizontalAdvance("关注")+18):
                    c==Unit?qMax(small?62:72,fm.horizontalAdvance("N·mm")+16):
                    c==Object?qMax(small?132:158,fm.horizontalAdvance("J27 后撑杆与轮架")+18):
                    (c==MinTime || c==MaxTime)?seconds:numeric;
                table->setColumnWidth(c,width);
            }
            table->fitQuantity();
        };
        sizeColumns(false);
        connect(inlineCurve,&QCheckBox::toggled,this,sizeColumns);
        connect(inlineCurve,&QCheckBox::toggled,this,toggleCurve);
        auto* strip=new QHBoxLayout;
        clock=new MxMotionUi::ReadoutStatus;
        clock->setObjectName("mxReadoutClock");
        clock->setTextInteractionFlags(Qt::TextSelectableByMouse);
        strip->addWidget(clock,1);
        auto* interval=new QPushButton("应用区间");
        auto* reset=new QPushButton("全程");
        interval->setObjectName("mxApplyReadoutRange");
        reset->setObjectName("mxResetReadoutRange");
        interval->setToolTip("按实际输出帧更新极值、曲线与导出区间，包含起止时刻。");
        reset->setToolTip("恢复全部有效帧，保持当前回放时刻。");
        range0=new QLineEdit; range1=new QLineEdit;
        range0->setObjectName("mxReadoutStart");range1->setObjectName("mxReadoutEnd");
        for(auto* el:{range0,range1}) {
            el->setMaximumWidth(100);
            el->setAccessibleName(el==range0?"起始时刻":"结束时刻");
            el->setToolTip(el==range0?"起始时刻，默认秒。可输入 20 ms，回车应用。":"结束时刻，默认秒。可输入 2.5 s，回车应用。");
            connect(el,&QLineEdit::returnPressed,interval,&QPushButton::click);
            connect(el,&QLineEdit::textChanged,this,[this]{rangeIssue.clear();tick();});
        }
        strip->addWidget(labels);strip->addWidget(rowFormat);
        strip->addWidget(new QLabel("区间 / s"));strip->addWidget(range0);
        strip->addWidget(new QLabel("至"));strip->addWidget(range1);
        strip->addWidget(interval);strip->addWidget(reset);
        layout->addLayout(strip);
        domain->setMinimumWidth(qMax(domain->minimumWidth(), domain->fontMetrics().horizontalAdvance("全部通道") + 38));
        search->setMinimumWidth(search->fontMetrics().horizontalAdvance("查找对象或分量") + 24);
        new MxMotionUi::ReadoutOverflow(this, tools, strip, compact, inlineCurve, labels, units,
                                        curve, copy, rowFormat, nullptr);
        connect(table,&QTableView::doubleClicked,this,[this](const QModelIndex& i) {
            if(i.column()==Unit) setRowFormat(i.row());
            else if(i.column()>=Minimum) model->jump(i.row(),i.column()>=Maximum);
            else if(i.column()>Watch) plot();
        });
        connect(labels,&QCheckBox::toggled,this,[this](bool visible){
            auto doc=wb->motionDocument();
            auto cfg=doc.root.value("measurementView").toObject();
            cfg["viewportLabels"]=visible;
            doc.root["measurementView"]=cfg;
            wb->commitMotionDocument(doc,"设置测量标注");
            tick();
        });
        connect(rowFormat,&QPushButton::clicked,this,[this]{setRowFormat(table->currentIndex().row());});
        connect(curve,&QPushButton::clicked,this,[this]{plot();});
        connect(search,&QLineEdit::textChanged,this,[this](QString q){model->query=q.trimmed();model->filter();tick();});
        connect(domain,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
            model->domain=domain->currentData().toString();model->filter();tick();
        });
        connect(only,&QCheckBox::toggled,this,[this](bool on){model->onlyWatched=on;model->filter();tick();});
        connect(units,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){
            model->si=i==1;
            const auto* result=wb->lastSolvedResult();
            const int a=model->first,b=model->last;
            model->reload();
            if(result && a>=0 && b>=a && b<int(result->frames.size()))
                model->interval(result->frames[a].seconds,result->frames[b].seconds);
            tick();
        });
        connect(compact,&QCheckBox::toggled,this,[this](bool on) {
            for(int c=Minimum;c<Count;++c) table->setColumnHidden(c,on);
            table->fitQuantity();
        });
        connect(interval,&QPushButton::clicked,this,[this]{setInterval();});
        connect(reset,&QPushButton::clicked,this,[this]{fullInterval();});
        auto refreshActions=[this,curve,copy,rowFormat,csv,interval,reset]{
            const auto* result=wb->lastSolvedResult();
            const bool available=result && !result->frames.empty();
            const bool active=available && table->currentIndex().isValid();
            curve->setEnabled(active);
            rowFormat->setEnabled(active);
            copy->setEnabled(available && table->selectionModel()->hasSelection());
            csv->setEnabled(available && (model->rowCount() || !model->watched.isEmpty()));
            for(auto* edit:{range0,range1})edit->setEnabled(available);
            interval->setEnabled(available);
            reset->setEnabled(available);
        };
        connect(model,&QAbstractItemModel::modelReset,this,refreshActions);
        connect(table->selectionModel(),&QItemSelectionModel::selectionChanged,this,refreshActions);
        connect(table->selectionModel(),&QItemSelectionModel::currentChanged,this,refreshActions);
        connect(menu,&QMenu::aboutToShow,this,[this,chosenRows,sample,allRows,exportMarks,exportBend]{
            exportBend->setVisible(hasCableBendData(wb->lastSolvedResult()));
            const bool selected=table->selectionModel()->hasSelection();
            chosenRows->setEnabled(selected);
            sample->setEnabled(selected);
            allRows->setEnabled(model->rowCount()>0);
            exportMarks->setEnabled(!model->watched.isEmpty());
        });
        connect(allRows,&QAction::triggered,this,[this]{saveChannels(ExportKind::Filtered);});
        connect(chosenRows,&QAction::triggered,this,[this]{saveChannels(ExportKind::Selected);});
        connect(sample,&QAction::triggered,this,[this]{saveChannels(ExportKind::Sample);});
        connect(exportMarks,&QAction::triggered,this,[this]{saveChannels(ExportKind::Anchors);});
        connect(exportBend,&QAction::triggered,this,[this]{saveChannels(ExportKind::Bends);});
        connect(copy,&QPushButton::clicked,this,[this]{
            QStringList lines;
            auto selected=table->selectionModel()->selectedRows();
            std::sort(selected.begin(),selected.end(),[](auto a,auto b){return a.row()<b.row();});
            for(auto row:selected) {
                QStringList fields;
                for(int c=Object;c<Count;++c) if(!table->isColumnHidden(c)) fields<<model->index(row.row(),c).data().toString();
                lines<<fields.join("\t");
            }
            if(!lines.isEmpty()) QApplication::clipboard()->setText(lines.join("\n"));
        });
        model->persist=[this]{
            auto config=wb->motionDocument().root.value("measurementView").toObject();
            auto keys=model->watched.values();std::sort(keys.begin(),keys.end());
            config["watched"]=QJsonArray::fromStringList(keys);
            auto doc=wb->motionDocument();
            doc.root["measurementView"]=config;
            wb->commitMotionDocument(doc,"更新关注的测量");
            tick();
        };
    }

    bool writeCsv(const QString& path,QString* error) {
        return applyDraft(error) && model->writeCsv(path,error);
    }
    void reload() {
        const auto* r=wb->lastSolvedResult();
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* view=vm?vm->getPreRenderWidget():nullptr;
        const auto revision=view?view->property("mxLoadedDocument").toULongLong():0;
        const auto documentId=wb->modelId;
        const auto name=wb->motionDocument().entity("scenarios",wb->sid).value("name").toString();
        if(wb->dock)wb->dock->setWindowTitle(name.isEmpty()?QStringLiteral("数值监测"):QStringLiteral("数值监测 · ")+name);
        if(documentId!=lastDocumentId || revision!=lastLoad || wb->sid!=lastScenario) {
            lastScenario=wb->sid;
            lastDocumentId=documentId;
            lastLoad=revision;
            lastRun.clear();
            model->domain.clear();
            model->query.clear();
            model->onlyWatched=false;
            const QSignalBlocker typing(search),watch(only);
            search->clear();
            only->setChecked(false);
        }
        const int a=model->first,b=model->last;
        const bool keep=r && !r->runId.isEmpty() && lastRun==r->runId && a>=0 && b>=a && b<int(r->frames.size());
        if(!keep)table->selectionModel()->clear();
        lastRun=r?r->runId:QString();
        const QSignalBlocker noChange(labels);
        labels->setChecked(wb->motionDocument().root.value("measurementView").toObject().value("viewportLabels").toBool());
        model->reload();
        const QSignalBlocker block(domain);
        domain->clear(); domain->addItem("全部通道","");
        for(const auto& row:model->rows) if(domain->findData(row.domain)<0) domain->addItem(row.domain,row.domain);
        domain->setCurrentIndex(std::max(domain->findData(model->domain),0));
        if(model->domain!=domain->currentData().toString()) {model->domain.clear();model->filter();}
        // 修改关注、显隐和单位不会生成新工况，按原选帧区间统计和导出。
        if(keep) {
            const auto from=r->frames[a].seconds,to=r->frames[b].seconds;
            model->interval(from,to);tick();
        } else fullInterval();
    }
    bool writeSelected(const QString& path,QString& error,int sample=-1) {
        if(sample<0 && !applyDraft(&error))return false;
        QVector<int> indices;
        const auto selected=table->selectionModel()->selectedRows();
        for(const auto& row:selected)if(row.isValid() && row.row()<model->visible.size())
            indices.append(model->visible.at(row.row()));
        if(indices.isEmpty()){error="请先选择要导出的行。";return false;}
        std::sort(indices.begin(),indices.end());
        return model->writeCsv(path,&error,&indices,sample);
    }
    bool writeAnchors(const QString& path,QString& error) {
        if(!wb->input || !wb->result){error="请先求解。";return false;}
        if(!applyDraft(&error))return false;
        QVector<MeasureMark> rows;
        for(const auto& item:model->rows)if(model->watched.contains(item.key))
            rows.append({MeasureMark::Point,item.key,item.object,item.unit,item.quantity,item.channel,item.component});
        return MeasureGlyphs::writeCsv(path,*wb->input,*wb->result,model->first,model->last,rows,error);
    }
    bool needsUpdates() const {return isVisible() || labels->isChecked();}
    void tick() {
        const auto* r=wb->lastSolvedResult();
        if(!r || !labels->isChecked())wb->showLabels({});
        if(!r || r->frames.empty()) {
            clock->setToolTip({});
            clock->setText("当前方案暂无结果，请先求解或载入结果归档");
            return;
        }
        const int i=wb->currentAnimationFrameIndex();
        if (i<0 || i>=int(r->frames.size())) {clock->setToolTip({});clock->setText("当前帧不可用");return;}
        model->setFrame(i);
        if(labels->isChecked() && i>=0 && i<int(r->frames.size())) updateLabels(*r,i);
        const auto label=rangeIssue.isEmpty()?
            (hasDraft()?QStringLiteral("区间待应用"):(r->complete()?QStringLiteral("求解完成"):terminationText(r->termination))):rangeIssue;
        clock->setText(QString("%1第 %2 / %3 帧   ·   %4 s   ·   %5 个通道").arg((wb->isHistoricalResult()?QStringLiteral("历史 · "):QString())+label+"   ")
            .arg(i+1).arg(r->frames.size()).arg(format(r->frames[i].seconds)).arg(model->rowCount()),
            (wb->isHistoricalResult() ? QStringLiteral("历史 · ") : QString()) + format(r->frames[i].seconds) + " s");
        clock->setToolTip("运行编号 "+r->runId+"\n"+r->diagnostics.join("\n"));
    }
private:
    MonitorSession* wb;
    QComboBox* domain;
    ReadoutTable* table;
    ReadoutModel* model;
    ReadoutTrend* trend;
    MxMotionUi::ReadoutStatus* clock;
    QCheckBox* labels;
    QLineEdit *range0,*range1;
    QLineEdit* search=nullptr;
    QCheckBox* only=nullptr;
    int lastDocumentId=-1,lastScenario=-1;
    QString rangeIssue;
    QString selectedChannel;
    QSet<QString> selectedKeys;
    int savedColumn=0,scrollX=0,scrollY=0;
    void rememberSelection() {
        auto* sel=table->selectionModel();
        selectedChannel=sel->currentIndex().data(Qt::UserRole).toString();
        savedColumn=sel->currentIndex().column();
        selectedKeys.clear();
        for(const auto& row:sel->selectedRows())selectedKeys.insert(row.data(Qt::UserRole).toString());
        scrollX=table->horizontalScrollBar()->value();
        scrollY=table->verticalScrollBar()->value();
    }
    void restoreSelection() {
        auto* sel=table->selectionModel();
        QModelIndex current;
        QItemSelection selection;
        int begin=-1;
        for(int i=0;i<model->rowCount();++i) {
            const auto& key=model->rows[model->visible[i]].key;
            if(key==selectedChannel)current=model->index(i,savedColumn);
            const bool chosen=selectedKeys.contains(key);
            if(chosen && begin<0)begin=i;
            if(begin>=0 && (!chosen || i==model->rowCount()-1)){
                selection.select(model->index(begin,0),model->index(chosen?i:i-1,Count-1));
                begin=-1;
            }
        }
        if(!selection.isEmpty())sel->select(selection,QItemSelectionModel::ClearAndSelect);
        if(!current.isValid() && !selection.isEmpty())current=selection.first().topLeft();
        if(current.isValid()){
            sel->setCurrentIndex(current,QItemSelectionModel::NoUpdate);
            table->verticalScrollBar()->setValue(scrollY);
            table->horizontalScrollBar()->setValue(scrollX);
        }
        selectedKeys.clear();
    }
    enum class ExportKind { Filtered, Selected, Sample, Anchors, Bends };
    void saveChannels(ExportKind mode) {
        const auto source=wb->source.lock();
        if(!source || (mode!=ExportKind::Sample && !applyDraft(nullptr)))return;
        // 文件选择窗打开时回放可以继续，单帧导出必须锁定用户发出命令时的帧。
        const int sample=model->frame;
        QString title="导出数值",file="测量结果.csv";
        if(mode==ExportKind::Selected){title="导出选中行";file="选中通道.csv";}
        if(mode==ExportKind::Sample){title="导出选中行的当前帧";file=QString("选中通道_第%1帧.csv").arg(sample+1);}
        if(mode==ExportKind::Bends){title="导出线缆弯曲检查";file="线缆弯曲检查.csv";}
        if(mode==ExportKind::Anchors){title="导出关注项与标注坐标";file="测量标注.csv";}
        const auto path=QFileDialog::getSaveFileName(this,title,file,"CSV 文件 (*.csv)");
        if(path.isEmpty())return;
        if(source!=wb->source.lock()){clock->setText("求解结果已更换，请重新选择通道");return;}
        QString error;
        bool saved=false;
        switch(mode){
        case ExportKind::Filtered:saved=writeCsv(path,&error);break;
        case ExportKind::Selected:saved=writeSelected(path,error);break;
        case ExportKind::Sample:saved=writeSelected(path,error,sample);break;
        case ExportKind::Anchors:saved=writeAnchors(path,error);break;
        case ExportKind::Bends:
            if (wb->input && wb->result)
                saved=exportCableBends(path,*wb->result,wb->input->document,model->first,model->last,error);
            else
                error=QStringLiteral("请先求解线缆模型。");
            break;
        }
        clock->setText(saved?QStringLiteral("已保存 ")+QFileInfo(path).fileName():error);
    }
    quint64 lastLoad=0;
    QString lastRun;
    void updateLabels(const RigidResult& r,int frame) {
        QStringList lines;
        QVector<MeasureMark> marks;
        for(const auto& item:model->rows) {
            if(!model->watched.contains(item.key) || item.channel>=int(r.channels.size())) continue;
            const double value=item.value(&r,frame);
            if(!std::isfinite(value)) continue;
            const auto& c=r.channels[item.channel];

            const bool sensor=c.sourceType=="sensors";
            QString name=item.object;
            if((!sensor && c.variable!="SignedForce") || c.components>1) name+=" · "+item.quantity;
            if(wb->isHistoricalResult())name.prepend("历史 · ");
            const auto reading=item.display(value)+" "+item.unit;
            lines<<name+"    "+reading;
            marks.append({MeasureMark::Point,item.key,name,item.unit,reading,item.channel,item.component,value});
        }
        wb->showLabels(lines,marks);
    }
    void setRowFormat(int row) {
        const auto* r=wb->lastSolvedResult();
        if(!r || row<0 || row>=model->visible.size()) {clock->setText("请先选择一个测量行");return;}
        const auto item=model->rows.at(model->visible.at(row));
        const auto original=r->channels.at(item.channel).unit;
        auto cfg=wb->motionDocument().root.value("measurementView").toObject();
        auto formats=cfg.value("rowFormats").toObject();
        const auto old=formats.value(item.key).toObject();
        MechMainWindow::mFramelessDialog dialog(this);
        dialog.setObjectName("mxMeasurementFormat");
        dialog.setWindowTitle("数值显示格式");dialog.resize(380,205);
        auto* form=new QFormLayout;
        auto* units=new QComboBox;
        units->setEditable(true);units->setObjectName("mxFormatUnit");
        units->addItem("跟随整体设置");
        QStringList choices{original,"mm","cm","m","in","s","ms","N","kN","mN","N·mm","N·m","mm/s","m/s","km/h","mm/s²","m/s²",
                            "°","rad","°/s","rad/s","rpm","W","kW","A","mA","V","mV","Pa","kPa","MPa","bar","L/min","m³/s"};
        choices.removeDuplicates();
        double factor=1;
        for(const auto& u:choices) if(!u.isEmpty() && convertPhysicalValue(1,original,u,factor)) units->addItem(u);
        if(!old.value("unit").toString().isEmpty()) units->setCurrentText(old.value("unit").toString());
        auto* decimals=new QSpinBox;decimals->setRange(-1,12);decimals->setSpecialValueText("自动");
        decimals->setObjectName("mxFormatDigits");decimals->setValue(item.decimals);
        auto* issue=new QLabel;
        issue->setWordWrap(true);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText("确定");
        buttons->button(QDialogButtonBox::Ok)->setObjectName("mxSaveFormat");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        form->addRow(new QLabel(item.object+" · "+item.quantity));
        form->addRow("显示单位",units);form->addRow("小数位数",decimals);
        auto* forceScale=new QDoubleSpinBox;
        forceScale->setObjectName("mxMeasureForceScale");
        forceScale->setDecimals(6);forceScale->setRange(0,1.e6);forceScale->setSingleStep(.25);
        forceScale->setValue(cfg["forceScale"].toDouble());
        forceScale->setSpecialValueText("仅显示方向");
        forceScale->setToolTip("所有力矢量共用。按当前视角投影所设长度，零表示只显示方向。");
        form->addRow("力矢量比例 (mm/N)",forceScale);
        form->addRow(issue);form->addRow(buttons);
        dialog.setExternalLayout(form);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
            QString u=units->currentText().trimmed();
            if(u==units->itemText(0)) u.clear();
            if(!u.isEmpty() && !convertPhysicalValue(1,original,u,factor)) {issue->setText("请填写与原单位 "+original+" 相容的单位。");return;}
            if(u.isEmpty() && decimals->value()<0) formats.remove(item.key);
            else formats[item.key]=QJsonObject{{"unit",u},{"decimals",decimals->value()}};
            dialog.accept();
        });
        if(dialog.exec()!=QDialog::Accepted) return;
        cfg["rowFormats"]=formats;
        cfg["forceScale"]=forceScale->value();
        auto doc=wb->motionDocument();
        doc.root["measurementView"]=cfg;
        wb->commitMotionDocument(doc,"修改测量单位与精度");
        reload();
    }
    bool hasDraft() const {
        const auto* r=wb->lastSolvedResult();
        if(!r || model->first<0 || model->last<model->first || model->last>=int(r->frames.size()))return false;
        return range0->text()!=format(r->frames[model->first].seconds,12)
            || range1->text()!=format(r->frames[model->last].seconds,12);
    }
    void syncInterval() {
        const QSignalBlocker a(range0),b(range1);
        rangeIssue.clear();
        const auto* r=wb->lastSolvedResult();
        if(!r || r->frames.empty()){range0->clear();range1->clear();}
        else{
            range0->setText(format(r->frames[model->first].seconds,12));
            range1->setText(format(r->frames[model->last].seconds,12));
        }
        tick();
    }
    void fullInterval() {
        const auto* r=wb->lastSolvedResult();
        if(r && !r->frames.empty())model->interval(r->frames.front().seconds,r->frames.back().seconds);
        syncInterval();
    }
    bool applyDraft(QString* error) {
        if(hasDraft())setInterval();
        if(rangeIssue.isEmpty())return true;
        if(error)*error=rangeIssue;
        return false;
    }
    void setInterval() {
        double start=0,end=0;
        QString error;
        if(!parsePhysicalValue(range0->text(),"s",start,error) || !std::isfinite(start))
            rangeIssue="起始时刻无效，请输入时间";
        else if(!parsePhysicalValue(range1->text(),"s",end,error) || !std::isfinite(end))
            rangeIssue="结束时刻无效，请输入时间";
        else if(start>end)rangeIssue="起始时刻不能晚于结束时刻";
        else if(!model->interval(start,end))rangeIssue="区间内没有有效帧";
        else{syncInterval();return;}
        tick();
    }
    void plot() {
        const auto* r=wb->lastSolvedResult();
        if(!r || !table->currentIndex().isValid()) {clock->setText("请先选择一个通道");return;}
        const auto& row=model->rows[model->visible[table->currentIndex().row()]];
        // 曲线组件按有效区段断开路径。分离帧没有接触坐标，不能据此丢弃整个时程。
        int valid = 0;
        for (int i = model->first; i <= model->last && valid < 2; ++i)
            if (std::isfinite(row.value(r, i))) ++valid;
        if(valid<2) {clock->setText("曲线至少需要两个有效帧");return;}
        MechMainWindow::mFramelessDialog d(this);
        d.setWindowTitle(row.object+" · "+row.quantity+" ("+row.unit+")");
        auto* l=new QVBoxLayout;
        l->addWidget(new ReadoutTrend(wb,model,table),1);
        d.setExternalLayout(l,true);d.resize(840,460);d.exec();
    }
};

static QPointer<MonitorSession> session;
static QPointer<MxMotionResultMonitor> panel;
void showTrialMonitor(QWidget* parent,int sid) {
    if(!session) {
        auto* dock=new QDockWidget("数值监测",parent);
        dock->setObjectName("mxMeasurementDock");
        session=new MonitorSession(dock);
        session->dock=dock;
        dock->setMinimumHeight(120+3*MxFunctions::UiMetrics::controlHeight());
        // 监测表使用全局 mxReadoutTable 样式，切换主题时同步重绘。
        panel=new MxMotionResultMonitor(session,dock);
        dock->setWidget(panel);
        if(auto* host=qobject_cast<QMainWindow*>(parent)) {
            host->addDockWidget(Qt::BottomDockWidgetArea,dock);
            // 低分辨率下为三维视口预留空间。只设置初次打开的高度，后续尊重手动拖动。
            const auto height=qBound(dock->minimumHeight(),host->height()/3,148+7*MxFunctions::UiMetrics::controlHeight());
            host->resizeDocks({dock},{height},Qt::Vertical);
        }
        else { dock->setFloating(true);dock->resize(1080,410); }
        auto bus=MotionWorkbenchSignals::instance();
        QObject::connect(bus,&MotionWorkbenchSignals::animationFrameChangedSig,dock,[](int scenario,int frame,double) {
            auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md=vm?vm->getModelData():nullptr;
            if(!md)return;
            if(session->modelId!=md->getModelDataID() || session->sid!=scenario){
                session->reload(scenario);panel->reload();
            }
            if(!session->result || frame<0 || frame>=int(session->result->frames.size()))return;
            session->index=frame;panel->tick();
        });
        QObject::connect(bus,&MotionWorkbenchSignals::solveFinishedSig,dock,[](int scenario,bool){
            session->index=0;session->reload(scenario);panel->reload();
        });
        QObject::connect(bus,&MotionWorkbenchSignals::extendedDocumentChangedSig,dock,[](int id) {
            if(session->modelId==id){session->reload(session->sid);panel->reload();}
        },Qt::QueuedConnection);
        QObject::connect(dock,&QDockWidget::visibilityChanged,dock,[](bool visible){
            if (session && !visible && session->dock && session->dock->isHidden())
                session->restoreViewport();
            // 视口标注可脱离数值表单独查看。隐藏停靠窗不改变关注和显隐选择。
            if(panel && session)panel->tick();
        });
        // 常规编辑器的写回不都触发扩展集合信号。提交后检查输入是否已与结果分离。
        auto change=[dock](auto sig){
            QObject::connect(MotionWorkbenchSignals::instance(),sig,dock,[]{
                if(session->result){session->reload(session->sid);panel->reload();}
            },Qt::QueuedConnection);
        };
        change(&MotionWorkbenchSignals::createUpdateMotionScenarioSig);
        change(&MotionWorkbenchSignals::createUpdateMotionJointSig);
        change(&MotionWorkbenchSignals::createUpdateMotionDriveSig);
        change(&MotionWorkbenchSignals::createUpdateMotionBodySig);
        change(&MotionWorkbenchSignals::createUpdateMotionSensorSig);
        change(&MotionWorkbenchSignals::createUpdateMotionVectorForceSig);
        change(&MotionWorkbenchSignals::createUpdateMotionSpringSig);
        change(&MotionWorkbenchSignals::createUpdateMotionControllerSig);
        change(&MotionWorkbenchSignals::createUpdateMotionControlInputSig);
        auto* timer=new QTimer(dock);
        QObject::connect(timer,&QTimer::timeout,dock,[]{
            auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md=vm?vm->getModelData():nullptr;
            if((md?md->getModelDataID():-1)!=session->modelId) {
                session->showLabels({});session->reload(-1);panel->reload();
            } else if(md && session->sid>=0) {
                const auto& rec=mxMotionRecord(md);
                const auto it=rec.solvedResults.find(session->sid);
                const auto changed=it==rec.solvedResults.end()?bool(session->result):
                    rec.solvedInputs.count(session->sid) && it->second!=session->source.lock();
                if(changed) {
                    session->showLabels({});session->reload(session->sid);panel->reload();
                }
            }
        });
        timer->start(250);
    }
    session->reload(sid);panel->reload();session->dock->show();session->dock->raise();panel->tick();
    QTimer::singleShot(0,session,[]{if (session) session->fitViewport();});
}
void refreshMonitorView(int id) {
    if(panel && session && session->dock && session->modelId==id)
        QTimer::singleShot(0,session->dock,[id]{
            if(session && panel && session->modelId==id){session->reload(session->sid);panel->reload();}
        });
}
bool exportTrialSelection(const QString& path,QString& error) {
    return panel && panel->writeSelected(path,error);
}
bool exportTrialAnchors(const QString& path,QString& error) {
    return panel && panel->writeAnchors(path,error);
}
bool exportTrialSelectedFrame(const QString& path,QString& error) {
    return panel && session && panel->writeSelected(path,error,session->currentAnimationFrameIndex());
}
bool exportTrialMonitor(const QString& path,QString* error) {
    return panel && panel->writeCsv(path,error);
}
} // namespace MxMotionExt
