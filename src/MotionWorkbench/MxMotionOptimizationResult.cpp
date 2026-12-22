#include "MxMotionOptimizationResult.h"
#include "UiPalette.h"
#include "UiMetrics.h"
#include <QComboBox>
#include <QCryptographicHash>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>
#include <cmath>
#include <algorithm>
#include <limits>

namespace MxMotionUi {
namespace {
QString digest(const QJsonObject& object) {
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(object).toJson(QJsonDocument::Compact),
                                                       QCryptographicHash::Sha256).toHex());
}
QString number(double value) {
    if(std::abs(value)>=1e-6 && std::abs(value)<1e-4)
        return QString::number(value,'f',8);
    return QString::number(value,'g',7);
}
QString status(const OptEvalMetrics& values) {
    return !values.calculated?"未完成":values.feasible?"满足约束":"未满足约束";
}
// 同一组参数可能多次出现。按实际参数定位首条完整记录，末轮并不一定给出最优参数。
int candidateRow(const OptimizationResult& result) {
    for(int i=0;i<result.trials.size();++i) {
        const auto trial=result.trials.at(i).toObject();
        if(!trial["calculated"].toBool() || trial["feasible"].toBool()!=result.candidate.feasible)continue;
        const auto values=trial["values"].toArray();
        if(values.size()!=result.values.size())continue;
        bool match=true;
        for(int j=0;j<values.size();++j) {
            if(!values[j].isDouble() || values[j].toDouble()!=result.values[j]){match=false;break;}
        }
        if(match)return i;
    }
    return -1;
}
QString assessment(const OptimizationResult& result) {
    QStringList parts;
    if(!result.history.isEmpty())parts<<QString("%1 轮迭代").arg(result.history.back().iteration);
    parts<<QString("%1 次评估").arg(result.evaluations);
    if(result.trials.size()==result.evaluations) {
        int feasible=0;
        for(const auto& item:result.trials) {
            const auto t=item.toObject();
            if(t["calculated"].toBool() && t["feasible"].toBool())++feasible;
        }
        parts<<QString("%1 组可行").arg(feasible);
    }
    if(result.cancelled)parts<<"已停止";
    if(result.applied)parts<<"已写回";
    else if(result.candidate.feasible)parts<<"未写回";
    else parts<<"无可行方案";
    return parts.join("  ·  ");
}
template<class List> QJsonArray numbers(const List& values) {
    QJsonArray a;
    for(double v:values)a.append(v);
    return a;
}
template<class List> bool readNumbers(const QJsonValue& value,List& out) {
    if(!value.isArray())return false;
    for(const auto& v:value.toArray()) {
        if(!v.isDouble() || !std::isfinite(v.toDouble()))return false;
        out.push_back(v.toDouble());
    }
    return true;
}
using Metric=double OptEvalMetrics::*;
struct Field {const char* key;Metric member;};
constexpr Field fields[]={
    {"objective",&OptEvalMetrics::objective},{"peakReactionN",&OptEvalMetrics::peakReactionForce},
    {"peakTorqueNmm",&OptEvalMetrics::peakTorqueNmm},{"peakComAccelMmS2",&OptEvalMetrics::peakComAccelMmS2},
    {"minTransmissionDeg",&OptEvalMetrics::minTransmissionDeg},{"minTimeS",&OptEvalMetrics::timeMin},
    {"minSingularValue",&OptEvalMetrics::minSingularValue},{"trajectoryRmseMm",&OptEvalMetrics::trajectoryRmseMm},
    {"actuatorRange",&OptEvalMetrics::actuatorRange},{"peakActuatorEffort",&OptEvalMetrics::peakActuatorEffort},
    {"peakPowerW",&OptEvalMetrics::peakPowerW},{"effortMarginPct",&OptEvalMetrics::effortMarginPct},
    {"powerMarginPct",&OptEvalMetrics::powerMarginPct},{"strokeMarginPct",&OptEvalMetrics::strokeMarginPct},
    {"vibBandPeakDb",&OptEvalMetrics::vibBandPeakDb},{"vibPeakFreqHz",&OptEvalMetrics::vibPeakFreqHz},
    {"vibFirstNatFreqHz",&OptEvalMetrics::vibFirstNatFreqHz},{"sensorMin",&OptEvalMetrics::sensorMin},
    {"sensorMax",&OptEvalMetrics::sensorMax},{"minClearanceMm",&OptEvalMetrics::minClearanceMm}
};
QJsonObject record(const OptEvalMetrics& m) {
    QJsonArray path,curve,matched,times;
    if(!m.timedPath.empty())for(const auto& row:m.timedPath) {path.append(QJsonArray{row[1],row[2],row[3]});times.append(row[0]);}
    else for(const auto& p:m.simulatedPathMm)path.append(QJsonArray{p.x(),p.y(),p.z()});
    for(const auto& row:m.matchedPath)matched.append(numbers(row));
    for(const auto& p:m.samples) curve.append(QJsonArray{p.x(),p.y()});
    QJsonObject o{{"calculated",m.calculated},{"feasible",m.feasible},{"issue",m.issue},
        {"measurementRange",m.measurementRange},{"sensorUnit",m.sensorUnit},{"rotation",m.rotation},
        {"hasSensor",m.hasSensor},{"hasClearance",m.clearance},{"hasTransmission",m.hasTransmission},
        {"hasActuator",m.hasActuator},{"hasPathError",m.hasPathError},{"hasVibration",m.hasVibration},
        {"pathMm",path},{"pathSeconds",times},{"matchedPath",matched},{"curve",curve},{"frequencyHz",numbers(m.vibFreqHz)},{"gainDb",numbers(m.vibMagDb)}};
    for(const auto& f:fields) o[QLatin1String(f.key)]=m.*f.member;
    return o;
}
bool readRecord(const QJsonObject& o,OptEvalMetrics& m) {
    m.calculated=o["calculated"].toBool();m.feasible=o["feasible"].toBool();
    m.issue=o["issue"].toString();m.measurementRange=o["measurementRange"].toString();
    m.sensorUnit=o["sensorUnit"].toString();m.rotation=o["rotation"].toBool();
    m.hasSensor=o["hasSensor"].toBool();m.clearance=o["hasClearance"].toBool();
    m.hasTransmission=o["hasTransmission"].toBool();m.hasActuator=o["hasActuator"].toBool();
    m.hasPathError=o["hasPathError"].toBool();m.hasVibration=o["hasVibration"].toBool();
    for(const auto& f:fields) {
        const auto value=o[QLatin1String(f.key)];
        if(!value.isDouble() || !std::isfinite(value.toDouble()))return false;
        m.*f.member=value.toDouble();
    }
    const auto times=o["pathSeconds"].toArray();
    if(!times.isEmpty() && times.size()!=o["pathMm"].toArray().size())return false;
    for(const auto& v:o["pathMm"].toArray()) {
        const auto a=v.toArray();
        if(a.size()!=3)return false;
        for(const auto& num:a)if(!num.isDouble() || !std::isfinite(num.toDouble()))return false;
        if(!times.isEmpty()) {
            const auto t=times[m.simulatedPathMm.size()];
            if(!t.isDouble() || (!m.timedPath.empty() && t.toDouble()<=m.timedPath.back()[0]))return false;
            m.timedPath.push_back({t.toDouble(),a[0].toDouble(),a[1].toDouble(),a[2].toDouble()});
        }
        m.simulatedPathMm.append({float(a[0].toDouble()),float(a[1].toDouble()),float(a[2].toDouble())});
    }
    if(!m.timedPath.empty() && m.timedPath.size()!=size_t(m.simulatedPathMm.size()))return false;
    for(const auto& v:o["matchedPath"].toArray()) {
        const auto a=v.toArray();
        std::array<double,8> row;
        if(a.size()!=int(row.size()))return false;
        for(int i=0;i<a.size();++i) {
            if(!a[i].isDouble() || !std::isfinite(a[i].toDouble()))return false;
            row[i]=a[i].toDouble();
        }
        if(row[0]<0 || row[0]>1 || (!m.matchedPath.empty() && row[0]<=m.matchedPath.back()[0]))return false;
        m.matchedPath.push_back(row);
    }
    for(const auto& v:o["curve"].toArray()) {
        const auto a=v.toArray();
        if(a.size()!=2 || !a[0].isDouble() || !a[1].isDouble() ||
            (!m.samples.isEmpty() && a[0].toDouble()<=m.samples.last().x()))return false;
        m.samples.push_back(QPointF(a[0].toDouble(),a[1].toDouble()));
    }
    return readNumbers(o["frequencyHz"],m.vibFreqHz) && readNumbers(o["gainDb"],m.vibMagDb) &&
           m.vibFreqHz.size()==m.vibMagDb.size();
}
constexpr auto unlimited=std::numeric_limits<double>::infinity();
struct MetricRow {
    QString title,unit;
    double before=0.,after=0.,lower=-unlimited,upper=unlimited;
    QString limits() const {
        if(std::isfinite(lower) && std::isfinite(upper))return number(lower)+" 至 "+number(upper);
        if(std::isfinite(lower))return "≥ "+number(lower);
        if(std::isfinite(upper))return "≤ "+number(upper);
        return {};
    }
};
QVector<MetricRow> compareRows(const OptimizationResult& r,const QJsonObject& config={},bool report=false) {
    const auto& a=r.baseline;const auto& b=r.candidate;
    QVector<MetricRow> rows;
    for(int i=0;i<r.variables.size();++i) {
        const auto o=r.variables.at(i).toObject();
        rows.append({o["name"].toString(),o["unit"].toString(),r.initialValues.value(i),r.values.value(i),
            o["lowerBound"].toDouble(-unlimited),o["upperBound"].toDouble(unlimited)});
    }
    if(report && a.hasPathError && b.hasPathError) {
        const auto cap=config["maxAllowedPosRmseMm"].toDouble(-1);
        rows.append({"轨迹均方根误差","mm",a.trajectoryRmseMm,b.trajectoryRmseMm,-unlimited,
                     config["enableTrajectoryFit"].toBool() && cap>=0?cap:unlimited});
    }
    if(a.hasSensor && b.hasSensor) {
        const bool bounded=config["boundSensor"].toBool();
        rows.append({"测量最大值",a.sensorUnit,a.sensorMax,b.sensorMax,-unlimited,
                     bounded?config["sensorMax"].toDouble(unlimited):unlimited});
        rows.append({"测量最小值",a.sensorUnit,a.sensorMin,b.sensorMin,
                     bounded?config["sensorMin"].toDouble(-unlimited):-unlimited});
    }
    if(a.hasTransmission && b.hasTransmission) {
        const bool check=config["enableTransmissionCheck"].toBool();
        rows.append({"最小传动角","°",a.minTransmissionDeg,b.minTransmissionDeg,
                     check?config["minAllowedTransmissionDeg"].toDouble(-unlimited):-unlimited});
        if(report)rows.append({"最小奇异值","",a.minSingularValue,b.minSingularValue,
                               check?config["minAllowedSingularValue"].toDouble(-unlimited):-unlimited});
    }
    // CSV 的项目顺序与此前的导出文件保持一致。
    if(!report && a.hasPathError && b.hasPathError)rows.append({"轨迹均方根误差","mm",a.trajectoryRmseMm,b.trajectoryRmseMm});
    if(a.clearance && b.clearance)rows.append({"最小净间隙","mm",a.minClearanceMm,b.minClearanceMm,0.});
    if(a.hasActuator && b.hasActuator) {
        rows.append({"作动器行程",a.rotation?"°":"mm",a.actuatorRange,b.actuatorRange});
        rows.append({"峰值出力",a.rotation?"N·m":"N",a.peakActuatorEffort,b.peakActuatorEffort});
        rows.append({"峰值功率","W",a.peakPowerW,b.peakPowerW});
    }
    if(a.hasVibration && b.hasVibration)rows.append({"频带峰值","dB",a.vibBandPeakDb,b.vibBandPeakDb});
    rows.append({"反力峰值","N",a.peakReactionForce,b.peakReactionForce});
    rows.append({"反力矩峰值","N·mm",a.peakTorqueNmm,b.peakTorqueNmm});
    rows.append({"质心峰值加速度","mm/s²",a.peakComAccelMmS2,b.peakComAccelMmS2});
    return rows;
}

QString cell(QString text) {
    text.replace('"',"\"\"");
    return "\""+text+"\"";
}
}

QString optimizationModelHash(const QJsonObject& doc) {
    auto data=doc["motionData"].toObject();
    data.remove("designOptimization");
    for(const auto& key:data.keys()) if(data[key].isArray() && data[key].toArray().isEmpty()) data.remove(key);
    return digest(data);
}
QString optimizationSettingsHash(QJsonObject block) {
    block.remove("result");
    return digest(block);
}

QJsonObject OptimizationResult::toJson() const {
    QJsonArray iterations;
    for(const auto& v:history) iterations.append(QJsonObject{{"iteration",v.iteration},{"evaluations",v.evalCount},
        {"objective",v.objectiveValue},{"minTransmissionDeg",v.minTransmissionDeg},{"minSingularValue",v.minSingularValue},
        {"trajectoryRmseMm",v.trajectoryRmseMm}});
    return {{"version",1},{"title",title},{"modelHash",modelHash},{"settingsHash",settingsHash},
        {"assemblyHash",assemblyHash},{"curveTitle",curveTitle},{"evaluations",evaluations},{"cancelled",cancelled},
        {"applied",applied},{"variables",variables},{"initialValues",numbers(initialValues)},{"values",numbers(values)},
        {"baseline",record(baseline)},{"candidate",record(candidate)},{"history",iterations},{"trials",trials}};
}

bool OptimizationResult::load(const QJsonObject& json) {
    if(json["version"].toInt()!=1)return false;
    OptimizationResult result;
    result.title=json["title"].toString();result.modelHash=json["modelHash"].toString();
    result.settingsHash=json["settingsHash"].toString();result.assemblyHash=json["assemblyHash"].toString();
    result.curveTitle=json["curveTitle"].toString();result.evaluations=json["evaluations"].toInt();
    result.cancelled=json["cancelled"].toBool();result.applied=json["applied"].toBool();
    result.variables=json["variables"].toArray();result.trials=json["trials"].toArray();
    if(!readRecord(json["baseline"].toObject(),result.baseline) ||
       !readRecord(json["candidate"].toObject(),result.candidate) || !result.candidate.calculated ||
       !readNumbers(json["initialValues"],result.initialValues) || !readNumbers(json["values"],result.values) ||
       result.variables.isEmpty() || result.variables.size()!=result.initialValues.size() || result.values.size()!=result.variables.size())
        return false;
    for(int i=0;i<result.variables.size();++i) {
        const auto o=result.variables[i].toObject();
        if(o["name"].toString().isEmpty() || !o["lowerBound"].isDouble() || !o["upperBound"].isDouble() ||
            result.values[i]<o["lowerBound"].toDouble() || result.values[i]>o["upperBound"].toDouble()) return false;
    }
    for(const auto& v:json["history"].toArray()) {
        const auto o=v.toObject();
        if(!o["objective"].isDouble() || o["evaluations"].toInt()<=0) return false;
        result.history.append({o["iteration"].toInt(),o["evaluations"].toInt(),o["objective"].toDouble(),
            o["minTransmissionDeg"].toDouble(),o["minSingularValue"].toDouble(),o["trajectoryRmseMm"].toDouble()});
    }
    if(result.history.isEmpty() || result.evaluations<result.history.back().evalCount) return false;
    // 早期工程在迭代开始时取样。已有完整评估表和最终解时，让末轮读数与该解一致。
    if(!result.cancelled && result.history.back().evalCount<result.evaluations &&
       result.trials.size()==result.evaluations && result.trials.last().toObject()["index"].toInt()==result.evaluations) {
        auto& last=result.history.back();
        if(last.iteration>0) {
            const auto& best=result.candidate;
            last={last.iteration,result.evaluations,best.objective,best.minTransmissionDeg,
                  best.minSingularValue,best.trajectoryRmseMm};
        }
    }
    *this=std::move(result);
    return true;
}

QString OptimizationResult::summary() const {
    const auto& a=baseline;const auto& b=candidate;
    const auto msg=QString("目标值 J    %1  →  %2").arg(a.calculated?number(a.objective):"未完成",number(b.objective));
    return title+"\n"+msg+"\n"+assessment(*this);
}

bool OptimizationResult::writeCsv(const QString& path,QString& error) const {
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)) {error=file.errorString();return false;}
    QTextStream s(&file);s.setCodec("UTF-8");s.setGenerateByteOrderMark(true);s.setRealNumberPrecision(16);
    s<<QStringLiteral("项目,单位,原方案,候选方案,差值\n");
    s<<cell(title)<<",,"<<(baseline.calculated?QString::number(baseline.objective,'g',16):QString())<<","<<candidate.objective<<",\n";
    s<<QStringLiteral("约束,,")<<cell(status(baseline))<<","<<cell(status(candidate))<<",\n";
    s<<QStringLiteral("说明,,")<<cell(baseline.issue)<<","<<cell(candidate.issue)<<",\n";
    for(const auto& row:compareRows(*this)) {
        s<<cell(row.title)<<","<<cell(row.unit)<<",";
        if(baseline.calculated)s<<row.before;
        s<<","<<row.after<<",";
        if(baseline.calculated)s<<row.after-row.before;
        s<<"\n";
    }
    s<<QStringLiteral("\n序号,计算完成,满足约束,目标值,说明");
    for(const auto& variable:variables) {
        const auto v=variable.toObject();
        s<<","<<cell(v["name"].toString()+" ["+v["unit"].toString()+"]");
    }
    s<<"\n";
    for(const auto& test:trials) {
        const auto o=test.toObject();
        s<<o["index"].toInt()<<","<<int(o["calculated"].toBool())<<","<<int(o["feasible"].toBool())<<",";
        if(o["calculated"].toBool())s<<o["objective"].toDouble();
        s<<","<<cell(o["issue"].toString());
        for(const auto& value:o["values"].toArray())s<<","<<value.toDouble();
        s<<"\n";
    }
    s<<QStringLiteral("\n迭代,评估次数,目标值,最小传动角 [°],轨迹均方根误差 [mm]\n");
    for(const auto& row:history) {
        s<<row.iteration<<","<<row.evalCount<<","<<row.objectiveValue<<",";
        if(candidate.hasTransmission)s<<row.minTransmissionDeg;
        s<<",";
        if(candidate.hasPathError)s<<row.trajectoryRmseMm;
        s<<"\n";
    }
    for(const auto* m:{&baseline,&candidate}) {
        const QString label=m==&baseline?QStringLiteral("原方案"):QStringLiteral("候选方案");
        if(!m->samples.empty()) {
            s<<"\n"<<label<<QStringLiteral("时间 [s],")<<cell(curveTitle)<<"\n";
            for(const auto& p:m->samples)s<<p.x()<<","<<p.y()<<"\n";
        }
        if(!m->matchedPath.empty()) {
            s<<"\n"<<label<<QStringLiteral("进度,时间 [s],X [mm],Y [mm],Z [mm],目标 X [mm],目标 Y [mm],目标 Z [mm],偏差 [mm]\n");
            for(const auto& row:m->matchedPath) {
                for(double value:row)s<<value<<",";
                s<<std::hypot(row[2]-row[5],row[3]-row[6],row[4]-row[7])<<"\n";
            }
        }
        if(!m->timedPath.empty()) {
            s<<"\n"<<label<<QStringLiteral("轨迹序号,时间 [s],X [mm],Y [mm],Z [mm]\n");
            int i=0;
            for(const auto& p:m->timedPath)s<<i++<<","<<p[0]<<","<<p[1]<<","<<p[2]<<","<<p[3]<<"\n";
        } else if(!m->simulatedPathMm.empty()) {
            s<<"\n"<<label<<QStringLiteral("轨迹序号,X [mm],Y [mm],Z [mm]\n");
            int i=0;
            for(const auto& p:m->simulatedPathMm)s<<i++<<","<<p.x()<<","<<p.y()<<","<<p.z()<<"\n";
        }
    }
    s.flush();
    if(s.status()!=QTextStream::Ok || !file.commit()){error=file.errorString();return false;}
    error.clear();return true;
}

namespace {
class ComparisonCurve final : public QWidget {
    QVector<QPointF> baseline,candidate;
    QString quantity;
    QComboBox* channel=nullptr;
    static QVector<QPointF> errors(const OptEvalMetrics& metrics) {
        QVector<QPointF> points;
        for(const auto& p:metrics.matchedPath)
            points.append({p[1],std::hypot(p[2]-p[5],p[3]-p[6],p[4]-p[7])});
        return points;
    }
public:
    ComparisonCurve(const OptimizationResult& result,QWidget* parent,bool preferError)
        : QWidget(parent),baseline(result.baseline.samples),candidate(result.candidate.samples),quantity(result.curveTitle) {
        setMinimumHeight(6*MxFunctions::UiMetrics::controlHeight());
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        if(!result.candidate.matchedPath.empty()) {
            const QString errorTitle="逐点空间误差 / mm";
            auto original=errors(result.baseline),proposed=errors(result.candidate);
            if(baseline.isEmpty() && candidate.isEmpty()) {
                baseline=std::move(original);candidate=std::move(proposed);quantity=errorTitle;
                return;
            }
            channel=new QComboBox(this);
            channel->setObjectName("mxOptComparisonChannel");
            channel->setAccessibleName("对比曲线");
            channel->addItems({errorTitle,quantity});
            channel->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
            channel->setCurrentIndex(1);
            connect(channel,qOverload<int>(&QComboBox::currentIndexChanged),this,
                [this,original,proposed,old=baseline,updated=candidate](int index){
                    baseline=index?old:original;
                    candidate=index?updated:proposed;
                    update();
                });
            if(preferError)channel->setCurrentIndex(0);
        }
    }
    void resizeEvent(QResizeEvent*) override {
        if(channel)channel->resize(std::min(channel->sizeHint().width()+MxFunctions::UiMetrics::baseG(),
            std::max(0,width()-250)),channel->height());
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing,true);
        using C=MxFunctions::UiPalette;
        const QColor old("#AF641A"),selected("#0C68B3");
        p.fillRect(rect(),C::surface());
        auto fm=fontMetrics();
        const int h=fm.height();
        p.setPen(C::text());
        const int top=channel?channel->height():h+6;
        if(!channel)p.drawText(QRect(4,0,width()-260,top),Qt::AlignLeft|Qt::AlignVCenter,quantity);
        auto legend=[&](int x,const QString& text,QColor color,Qt::PenStyle style) {
            p.setPen(QPen(color,2,style));
            p.drawLine(x,top/2,x+30,top/2);
            p.setPen(C::text());p.drawText(QRect(x+37,0,75,top),Qt::AlignLeft|Qt::AlignVCenter,text);
        };
        legend(width()-235,"原方案",old,Qt::DashLine);
        legend(width()-118,"候选方案",selected,Qt::SolidLine);
        if(candidate.isEmpty() && baseline.isEmpty()) return;
        double x0=1.e100,x1=-1.e100,y0=1.e100,y1=-1.e100;
        for(const auto* series:{&baseline,&candidate}) for(const auto& v:*series) {
            x0=std::min(x0,v.x());x1=std::max(x1,v.x());y0=std::min(y0,v.y());y1=std::max(y1,v.y());
        }
        double pad=y0==y1?std::max(1.e-5,std::abs(y0)*.05):.04*(y1-y0);
        y0-=pad;y1+=pad;
        if(x0==x1)x1+=1.;
        const QRectF plot(86,top+h/2,width()-126,height()-top-2*h-h/2-10);
        auto project=[&](const QPointF& pt) {
            return QPointF(plot.left()+plot.width()*(pt.x()-x0)/(x1-x0),
                            plot.bottom()-plot.height()*(pt.y()-y0)/(y1-y0));
        };
        for(int i=0;i<=4;++i) {
            const double x=plot.left()+plot.width()*i/4.,y=plot.bottom()-plot.height()*i/4.;
            p.setPen(C::border());p.drawLine(QPointF(x,plot.top()),QPointF(x,plot.bottom()));
            p.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
            p.setPen(C::muted());
            p.drawText(QRectF(x-40,plot.bottom()+3,80,h),Qt::AlignCenter,QString::number(x0+(x1-x0)*i/4.,'g',5));
            p.drawText(QRectF(0,y-h*.5,plot.left()-7,h),Qt::AlignRight|Qt::AlignVCenter,
                       QString::number(y0+(y1-y0)*i/4.,'g',5));
        }
        p.drawText(QRectF(plot.left(),height()-h,plot.width(),h),Qt::AlignCenter,"时间 / s");
        for(const auto* series:{&baseline,&candidate}) {
            if(series->isEmpty())continue;
            QPainterPath path(project(series->first()));
            for(int i=1;i<series->size();++i)path.lineTo(project(series->at(i)));
            p.setPen(series==&baseline?QPen(old,2,Qt::DashLine):QPen(selected,2.2));
            p.drawPath(path);
        }
    }
};
}

QWidget* optimizationTrials(const OptimizationResult& result,QWidget* parent) {
    const auto n=result.variables.size();
    const int selected=candidateRow(result);
    auto* table=new QTableWidget(result.trials.size(),n+4,parent);
    table->setObjectName("mxOptTrials");
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    QStringList labels{"序号"};
    for(const auto& item:result.variables) {
        const auto v=item.toObject();
        auto name=v["name"].toString();
        if(!v["unit"].toString().isEmpty())name+=" / "+v["unit"].toString();
        labels<<name;
    }
    labels<<"目标值"<<"约束"<<"说明";
    table->setHorizontalHeaderLabels(labels);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(n+3,QHeaderView::Stretch);
    for(int i=0;i<result.trials.size();++i) {
        const auto trial=result.trials[i].toObject();
        auto set=[&](int col,const QString& value) {
            auto* item=new QTableWidgetItem(value);
            item->setToolTip(value);
            item->setTextAlignment((col<n+2?Qt::AlignRight:Qt::AlignLeft)|Qt::AlignVCenter);
            table->setItem(i,col,item);
        };
        set(0,QString::number(trial["index"].toInt()));
        const auto values=trial["values"].toArray();
        for(int j=0;j<n;++j)
            set(1+j,j<values.size()?number(values[j].toDouble()):"—");
        const bool complete=trial["calculated"].toBool();
        const bool ok=trial["feasible"].toBool();
        set(n+1,complete?number(trial["objective"].toDouble()):"—");
        set(n+2,!complete?"未完成":ok?"满足":"超限");
        QStringList notes;
        if(i==0)notes<<"原方案";
        if(i==selected && ok)notes<<(result.applied?"已写回方案":"候选方案");
        if(!trial["issue"].toString().isEmpty())notes<<trial["issue"].toString();
        set(n+3,notes.join("  ·  "));
        if(!complete || !ok)table->item(i,n+2)->setForeground(QColor("#A64021"));
    }
    if(selected>=0 && result.candidate.feasible)table->selectRow(selected);
    return table;
}

QWidget* optimizationComparison(const OptimizationResult& result,QWidget* parent,
                                const QJsonObject& settings,bool historical,bool initialOnly) {
    using U=MxFunctions::UiMetrics;
    const bool matched=!settings.isEmpty() && result.settingsHash==optimizationSettingsHash(settings);
    const auto config=matched?settings["config"].toObject():QJsonObject();
    const auto objective=config["objectiveIndex"].toInt(-1);
    auto* page=new QWidget(parent);
    page->setObjectName("mxOptimizationComparison");
    auto* layout=new QVBoxLayout(page);
    const int gap=U::baseG();
    layout->setContentsMargins(gap,gap,gap,gap);layout->setSpacing(U::rowGap());
    const auto& a=result.baseline;
    const auto& b=result.candidate;
    QString title=result.title;
    if(objective==4 && !title.contains("mm"))title+=" / mm";
    QString header=title+"     目标值 J    "+(a.calculated?number(a.objective):QString("未完成"));
    if(initialOnly)header="初值评估    "+header;
    else header+="  →  "+number(b.objective)+"      "+assessment(result);
    if(historical)header="历史方案    "+header;
    auto* heading=new QLabel(header,page);
    heading->setObjectName("mxOptResultHeading");
    heading->setTextFormat(Qt::PlainText);
    heading->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto f=heading->font();f.setPixelSize(U::buttonFontSize());f.setBold(true);
    heading->setFont(f);heading->setWordWrap(true);layout->addWidget(heading);
    const int selected=candidateRow(result);
    QString stateText="原方案    "+status(a)+"   "+a.issue;
    if(!initialOnly) {
        stateText+="\n"+QString(b.feasible?"候选方案":"评估方案");
        if(selected>=0)stateText+=QString("（第 %1 组）").arg(result.trials.at(selected).toObject()["index"].toInt());
        stateText+="    "+status(b)+"   "+b.issue;
    }
    if(historical)stateText+="    历史数据仅供查看，请重新寻优。";
    auto* state=new QLabel(stateText,page);
    state->setTextInteractionFlags(Qt::TextSelectableByMouse);
    state->setWordWrap(true);state->setTextFormat(Qt::PlainText);layout->addWidget(state);
    const auto rows=compareRows(result,config,true);
    auto* table=new QTableWidget(rows.size(),6,page);
    table->setObjectName("mxOptBeforeAfterTable");
    table->setHorizontalHeaderLabels({"参数与指标","单位","原方案",b.feasible?"候选方案":"评估方案","变化量","范围与约束"});
    table->setColumnHidden(3,initialOnly);table->setColumnHidden(4,initialOnly);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
    table->horizontalHeader()->setMinimumSectionSize(80);
    for(int i=0;i<rows.size();++i) {
        const auto& row=rows.at(i);
        const bool variable=i<result.variables.size();
        const bool known=variable || a.calculated;
        const QStringList values={row.title,row.unit,known?number(row.before):"—",number(row.after),
            known?number(row.after-row.before):"—",row.limits()};
        for(int j=0;j<values.size();++j) {
            if(table->isColumnHidden(j))continue;
            auto* item=new QTableWidgetItem(values[j]);
            item->setToolTip(values[j]);
            if(j>=2)item->setTextAlignment(Qt::AlignVCenter|Qt::AlignRight);
            if(variable && j==3)item->setForeground(QColor("#0C68B3"));
            if((j==2 && known) || j==3) {
                const double value=j==2?row.before:row.after;
                if(value<row.lower || value>row.upper) {
                    item->setForeground(QColor("#A64021"));
                    auto warning=table->font();warning.setBold(true);item->setFont(warning);
                    item->setToolTip(values[j]+" 超限，要求 "+row.limits()+" "+row.unit);
                }
            }
            table->setItem(i,j,item);
        }
    }
    layout->addWidget(table,7);
    if(!initialOnly && (!a.samples.isEmpty() || !b.samples.isEmpty() || !b.matchedPath.empty()))
        layout->addWidget(new ComparisonCurve(result,page,objective==4 || (objective<0 && title.contains("轨迹"))),5);
    return page;
}
} // namespace MxMotionUi
