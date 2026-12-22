#include "MxMotionResultLabels.h"
#include "MxReadoutGeometry.h"
#include "MxMotionLiveReadout.h"
#include "NativePhysicalInput.h"
#include "UiMetrics.h"
#include <QHeaderView>
#include <QLabel>
#include <QDialog>
#include <QSet>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <chrono>
#include <algorithm>
#include <mutex>
#include <cmath>

namespace MxMotionUi {
namespace {
struct Field {
    int channel=-1,axis=0;
    QString name,unit;
    double scale=1.;
    int decimals=-1;
};
struct Screen {
    size_t frame=0;
    double time=0;
    QVector<Field> fields;
    QVector<double> values;
    MotionOcc::MeasurementFrame sample;
    std::vector<MxRender::MeasurementLabel> labels;
};

class ProgressReadings {
    using Clock=std::chrono::steady_clock;
    std::mutex lock;
    Screen latest;
    Clock::time_point refresh{};
    std::vector<QJsonObject> definitions;
    MotionOcc::NativeMotionDocument doc;
    QSet<QString> watched;
    QJsonObject formats;
    bool explicitList=false;
    QVector<Field> layout;
public:
    MeasurementDisplay display;
    explicit ProgressReadings(const MotionOcc::NativeMotionDocument& doc) : doc(doc) {
        const auto cfg=doc.root.value("measurementView").toObject();
        explicitList=cfg.contains("watched");
        for (const auto& key:cfg.value("watched").toArray()) watched.insert(key.toString());
        formats=cfg.value("rowFormats").toObject();
        for (const auto& v:doc.collection("sensors")) {
            auto row=v.toObject();
            if (row.value("enabled").toBool(true)) definitions.push_back(row);
        }
    }
    bool visible() const {return explicitList?!watched.isEmpty():!definitions.empty();}
    bool ready() const {return Clock::now()>=refresh;}
    void configure(const std::vector<MotionOcc::ResultChannel>& channels) {
        layout.clear();
        for (int i=0;i<int(channels.size());++i) {
            const auto& c=channels[i];
            const auto row=doc.entity(c.sourceType,c.sourceId);
            const bool sensor=c.sourceType=="sensors";
            const bool reading=sensor && c.variable=="SensorValue";
            const QString mode=row.value("componentMode").toString("Magnitude");
            const bool vector=c.components==3;
            if((!vector && c.components!=1) || c.values.size()!=size_t(c.components))continue;
            for(int k=0;k<(vector?4:1);++k) {
                const auto component=k==3?-1:k;
                const QString key=QString("%1/%2/%3/%4").arg(c.sourceType).arg(c.sourceId).arg(c.variable).arg(component);
                const QString part=vector?(k==3?"模值":QString("XYZ").mid(k,1)):QString();
                const bool byDefault=!vector || mode=="All" || (k==3?mode=="Magnitude":mode==part);
                if (explicitList?!watched.contains(key):!byDefault || !reading) continue;
                auto name=row.value("name").toString(QString("#%1").arg(c.sourceId));
                if(sensor) name=QString("S%1 · %2").arg(c.sourceId).arg(name);
                if(!reading) name+=" · "+resultVariableLabel(c.sourceType,c.variable);
                if (!part.isEmpty()) name+=" · "+part;
                Field f{i,component,name,c.unit};
                const auto format=formats.value(key).toObject();
                const auto unit=format.value("unit").toString();
                double factor=1.;
                if (!unit.isEmpty() && MotionOcc::convertPhysicalValue(1.,c.unit,unit,factor)) {
                    f.unit=unit;f.scale=factor;
                }
                f.decimals=std::clamp(format.value("decimals").toInt(-1),-1,12);
                layout.append(f);
            }
        }
    }
    void publish(MotionOcc::MeasurementFrame&& sample) {
        refresh=Clock::now()+std::chrono::milliseconds(65);
        if(sample.readings.empty()) return;
        const auto& channels=sample.readings;
        configure(channels);
        Screen s;
        s.frame=sample.count;
        s.time=sample.time;
        for (const auto& f:layout) {
            const auto& c=channels[f.channel];
            auto* p=c.values.data();
            const auto value=(f.axis<0?std::hypot(p[0],p[1],p[2]):p[f.axis])*f.scale;
            if(!std::isfinite(value))continue;
            s.fields.append(f);
            s.values.append(value);
        }
        if(display && !sample.poses.empty()) {
            const ReadoutGeometryIndex geometry(&doc,channels);
            const double mmPerN=doc.root["measurementView"].toObject()["forceScale"].toDouble();
            for(int i=0;i<s.fields.size();++i) {
                const auto& field=s.fields[i];
                const auto& value=channels[field.channel];
                const auto number=field.decimals<0?QString::number(s.values[i],'g',9):QString::number(s.values[i],'f',field.decimals);
                MxRender::MeasurementLabel label;
                label.reading=number+" "+field.unit;
                label.text=field.name+"    "+label.reading;
                geometry.resolve(sample.poses,0,value,field.axis).project(label,mmPerN);
                if(label.span)label.rulerValue=s.values[i];
                s.labels.push_back(std::move(label));
            }
            s.sample=std::move(sample);
        }
        std::lock_guard<std::mutex> guard(lock);
        latest=std::move(s);
    }
    Screen read() {std::lock_guard<std::mutex> guard(lock);return latest;}
};

QWidget* createReadingsWidget(QWidget* parent,const std::shared_ptr<ProgressReadings>& state) {
    auto* box=new QWidget(parent);
    auto* root=new QVBoxLayout(box);
    root->setContentsMargins(0,0,0,0);root->setSpacing(4);
    auto* info=new QLabel("正在等待首个有效测量帧",box);
    info->setTextFormat(Qt::PlainText);
    info->setObjectName("mxAcceptedFrame");
    auto* view=new QTableWidget(0,3,box);
    view->setObjectName("mxSolvingMeasurements");
    view->setHorizontalHeaderLabels({"测量与分量","当前值","单位"});
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setAlternatingRowColors(true);
    view->verticalHeader()->hide();
    view->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    view->setColumnWidth(1,116);
    view->setColumnWidth(2,84);
    const int h=MxFunctions::UiMetrics::controlHeight();
    view->verticalHeader()->setDefaultSectionSize(h);
    view->setFixedHeight(view->horizontalHeader()->sizeHint().height()+h*4+4);
    root->addWidget(info);root->addWidget(view);
    auto* timer=new QTimer(box);
    QObject::connect(timer,&QTimer::timeout,box,[state,view,info,last=size_t(0)]() mutable {
        auto snap=state->read();
        if (snap.frame==last) return;
        last=snap.frame;
        if(state->display && !snap.sample.poses.empty()) {
            if(auto* dialog=qobject_cast<QDialog*>(view->window());dialog && !dialog->property("previewPositioned").toBool()) {
                auto* owner=dialog->parentWidget();
                if(owner && owner->width()>2*dialog->width()+60 && owner->height()>dialog->height()+50) {
                    const auto pt=owner->mapToGlobal({owner->width()-dialog->width()-22,owner->height()-dialog->height()-42});
                    dialog->move(pt);
                }
                dialog->setProperty("previewPositioned",true);
            }
            state->display(snap.sample,snap.labels);
        }
        info->setText(QString("已接受第 %1 帧   ·   %2 s   ·   %3 项测量").arg(last).arg(snap.time,0,'g',9).arg(snap.fields.size()));
        if (view->rowCount()!=snap.fields.size()) {
            view->setRowCount(snap.fields.size());
            for(int i=0;i<snap.fields.size();++i) {
                const auto& f=snap.fields[i];
                auto* title=new QTableWidgetItem(f.name);
                title->setToolTip(f.name);view->setItem(i,0,title);
                auto* value=new QTableWidgetItem;
                value->setTextAlignment(Qt::AlignVCenter|Qt::AlignRight);view->setItem(i,1,value);
                view->setItem(i,2,new QTableWidgetItem(f.unit));
            }
        }
        for(int i=0;i<snap.values.size();++i) {
            const int places=snap.fields[i].decimals;
            view->item(i,0)->setText(snap.fields[i].name);
            view->item(i,2)->setText(snap.fields[i].unit);
            auto* cell=view->item(i,1);
            cell->setText(places<0?QString::number(snap.values[i],'g',9):QString::number(snap.values[i],'f',places));
            cell->setToolTip(QString::number(snap.values[i],'g',17));
        }
    });
    timer->start(75);
    return box;
}
}
void bindLiveMeasurementTable(const MotionOcc::NativeMotionDocument& doc,MxUi::AsyncTaskOptions& options,
                              MotionOcc::SolverCallbacks& callbacks,MeasurementDisplay display) {
    auto shared=std::make_shared<ProgressReadings>(doc);
    if(!shared->visible()) return;
    options.createDetailWidget=[shared](QWidget* parent){return createReadingsWidget(parent,shared);};
    shared->display=std::move(display);
    callbacks.requestMeasurementFrame=[shared]{return shared->ready();};
    callbacks.measurementFrame=[shared](MotionOcc::MeasurementFrame&& sample){shared->publish(std::move(sample));};
}
}
