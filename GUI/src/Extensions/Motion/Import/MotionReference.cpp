#include "MotionReference.h"
#include "MotionSourceUnits.h"
#include "MotionReactionBalance.h"
#include "MotionMigration_p.h"
#include "../MxMotionResultLabels.h"
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace MxMotionExt::Migration {
namespace {
using namespace MotionOcc;
QString decimal(double value) {return QString::number(value,'g',17);}
QString csvCell(QString text)
{
    // 来自文件的字符串只能作为普通文本写出，防止电子表格解释为公式。
    if (QString("=+-@").contains(text.trimmed().left(1))) text.prepend('\'');
    return "\""+text.replace('"',"\"\"").replace('\r',' ').replace('\n',' ')+"\"";
}

QStringList csvFields(const QString& line)
{
    QStringList values;
    QString field;
    bool quoted=false;
    for (int i=0;i<line.size();++i) {
        const auto c=line.at(i);
        if (c=='"') {
            if (quoted && i+1<line.size() && line[i+1]=='"') {++i;field+='"';}
            else quoted=!quoted;
        } else if (!quoted && c==',') { values << field.trimmed();field.clear(); }
        else field+=c;
    }
    if (quoted) return {};
    values << field.trimmed();
    return values;
}

QString columnName(const Signal& signal)
{
    return signal.label+" ["+signal.unit+"]";
}

int requestKind(const QString& kind)
{
    if (kind=="D" || kind=="DISPLACEMENT") return 1;
    if (kind=="V" || kind=="VELOCITY") return 2;
    if (kind=="A" || kind=="ACCELERATION") return 3;
    if (kind=="F" || kind=="FORCE") return 4;
    return 5;
}

struct Column {
    int offset=-1;
    double factor=1.;
};

class Reader {
    Comparison& output;
    const QJsonObject& metadata;
    QVector<Column> columns;
    QStringList content;
    int row=0;
    QString next()
    {
        while (row<content.size()) {
            auto text=content.at(row++).trimmed();
            if (!text.isEmpty()) return text;
        }
        return {};
    }
    static bool scalars(const QString& line,QVector<double>& v,int count)
    {
        const auto parts=line.simplified().split(' ',QString::SkipEmptyParts);
        if (parts.size()!=count) return false;
        for (const auto& field:parts) {
            double x=0;
            if (!number(field,x)) return false;
            v << x;
        }
        return true;
    }
    int stride=1;
    bool finishSeries(int count) {
        if (!count || (stride>1 && count<3) || qint64(count-1)*stride+1!=output.seconds.size()) return false;
        if (stride==1) return true;
        // 只抽取源输出时刻对应的本地帧。保留求解器的全量原件，禁止插值或裁去缺失的尾部。
        output.localStride=stride;
        auto select=[&](QVector<double>& values) {
            for (int n=1;n<count;++n) values[n]=values.at(n*stride);
            values.resize(count);
        };
        select(output.seconds);
        for (auto& c:output.signalsList) select(c.values);
        return true;
    }
    bool accept(double time,int sample,const QVector<double>& input)
    {
        const auto& times=output.seconds;
        if (!std::isfinite(time) || sample>=times.size()) return false;
        if (sample==1) {
            const auto iter=std::lower_bound(times.cbegin()+1,times.cend(),time);
            int k=int(iter-times.cbegin());
            if (k==times.size() || (k>1 && std::abs(time-times[k-1])<std::abs(time-times[k]))) --k;
            stride=k;
        }
        if (qint64(sample)*stride>=times.size()) return false;
        const int frame=sample*stride;
        // 外部文本结果的时间常为六位有效数字。舍入误差必须小于半个采样间隔。
        const double expected=output.seconds[frame];
        double tolerance=std::max(1.e-12,5.1e-6*std::abs(expected));
        if (frame>0) tolerance=std::min(tolerance,.49*(expected-output.seconds[frame-1]));
        if (frame+1<output.seconds.size()) tolerance=std::min(tolerance,.49*(output.seconds[frame+1]-expected));
        if (std::abs(time-expected)>tolerance) return false;
        for (int k=0;k<columns.size();++k) {
            const auto& c=columns[k];
            if (c.offset<0) continue;
            if (c.offset>=input.size() || !std::isfinite(input.at(c.offset)*c.factor)) return false;
            output.signalsList[k].reference.append(input.at(c.offset)*c.factor);
        }
        return true;
    }
    QString readReq()
    {
        static const QRegularExpression format(R"(^A\.R3\s.*\b3D\s*$)");
        if (!format.match(next()).hasMatch()) return "结果文件版本或编码未知，请选用三维文本结果";
        if (row>=content.size()) return "缺少结果文件标题";
        ++row;
        const auto items=next().simplified().split(' ');
        if (items.size()!=3) return "结果文件缺少单位或请求数";
        bool ok=false;
        const int count=items[0].toInt(&ok);
        double consistency=0.;
        if (!ok || count<=0 || count>10000) return "请求数量无效或过多";
        const auto units=metadata["units"].toObject();
        if (!number(items[2],consistency) || !verifyResultUnits(metadata,items[1],consistency))
            return "参考文件的单位标识或比例与导入模型不匹配，请选择同一单位制的结果文件";
        const auto seconds=units["timeToSeconds"].toDouble();
        QMap<int,QPair<int,int>> requests,ends;
        for (int i=0;i<count;++i) {
            const auto fields=next().simplified().split(' ');
            if (fields.size()!=5) return "请求定义缺失或格式不支持";
            const int id=fields[0].toInt(),kind=fields[1].toInt();
            const int comment=fields[4].toInt(&ok);
            if (!ok || id<=0 || requests.contains(id) || kind<1 || kind>5 || comment<0 || comment>100000)
                return "请求类型、名称或对应关系无效";
            if (comment>0 && (++row)>content.size()) return "请求说明不完整";
            requests[id]=qMakePair(i,kind);
            ends[id]=qMakePair(fields[2].toInt(),fields[3].toInt());
        }
        // A.R3 每条请求固定六个数，F1、F5 没有直接列，不能将其余分量前移。
        static const QVector<int> fields{2,3,4,6,7,8};
        QSet<int> used;
        for (int k=0;k<columns.size();++k) {
            auto& ch=output.signalsList[k];
            const auto index=fields.indexOf(ch.slot);
            if (index<0 || ch.request<=0 || !requests.contains(ch.request)) {ch.status="缺少对应请求"; continue;}
            const auto definition=requests.value(ch.request);
            if (definition.second!=ch.kind) {ch.status="请求类型不同";continue;}
            const auto pair=ends[ch.request];
            if ((ch.sourceI>0 && pair.first!=ch.sourceI) || (ch.sourceJ>0 && pair.second!=ch.sourceJ)) {
                ch.status="请求的标记点或作用端不同";continue;
            }
            used.insert(ch.request);
            auto& col=columns[k];
            col.offset=definition.first*6+index;
            // 查表函数调用直接返回原表的数值。其余请求按已核实的量纲折到本地输出单位。
            col.factor=ch.rawTableValue?1.:resultScale(units,ch.unit);
        }
        for (int id:requests.keys())
            if (!used.contains(id)) output.differences << QStringLiteral("参考文件有未对应的请求，已保留原件");
        int n=0;
        for (;;) {
            const auto timestamp=next();
            if (timestamp.isEmpty()) break;
            double time=0;
            if (!number(timestamp,time)) return QStringLiteral("时间无效，位于第 %1 行").arg(row);
            QVector<double> values;
            values.reserve(6*count);
            for (int j=0;j<count;++j)
                if (!scalars(next(),values,6)) return QStringLiteral("结果在 %1 s 附近缺列、被截断或存在无效数值").arg(time);
            time*=seconds;
            if (!std::isfinite(time) || !accept(time,n,values)) return QStringLiteral("参考和本地结果在 %1 s 附近的采样时刻不一致").arg(time);
            ++n;
        }
        return finishSeries(n)?QString{}:QStringLiteral("参考与本地结果的有效时间范围不一致");
    }
    QString readCsv()
    {
        const auto titles=csvFields(next());
        if (titles.size()<2 || titles.size()>16384 || !QStringList{"时间 [s]","Time [s]","time_s"}.contains(titles.first()))
            return "首列应为时间 [s]，后续列名及单位请与导出的数据一致";
        QSet<QString> seen;
        for (const auto& name:titles) {
            if (seen.contains(name) || name.isEmpty()) return "表头有重复列或空白列";
            seen.insert(name);
        }
        for (int i=0;i<columns.size();++i) {
            auto& ch=output.signalsList[i];
            auto name=columnName(ch);
            if (QString("=+-@").contains(name.trimmed().left(1))) name.prepend('\'');
            columns[i].offset=titles.indexOf(name);
            seen.remove(name);
            if (columns[i].offset<0) ch.status=QStringLiteral("缺列或单位不同");
        }
        int missed=0;
        for (int i=1;i<titles.size();++i) {
            const auto& title=titles.at(i);
            if (!seen.contains(title)) continue;
            if ((title.endsWith(" 参考") || title.endsWith(" 差值")) &&
                !seen.contains(title.left(title.size()-3)) && titles.contains(title.left(title.size()-3))) continue;
            if (++missed<=12) output.differences << QStringLiteral("参考列无对应分量或单位不一致　%1").arg(title.left(180));
        }
        if (missed>12) output.differences << QStringLiteral("另有 %1 列未对应").arg(missed-12);
        int n=0;
        for (;;) {
            const auto rowText=next();
            if (rowText.isEmpty()) break;
            const auto text=csvFields(rowText);
            if (text.size()!=titles.size()) return QStringLiteral("第 %1 行的列数不一致").arg(row);
            QVector<double> values;
            for (const auto& cell:text) {
                double value=0;
                if (!number(cell,value)) return QStringLiteral("第 %1 行缺测或数值无效").arg(row);
                values << value;
            }
            if (!accept(values.first(),n++,values)) return QStringLiteral("第 %1 行的时间与本地结果不一致").arg(row);
        }
        return finishSeries(n)?QString{}:QStringLiteral("文件截断或总帧数不一致");
    }
public:
    Reader(Comparison& data,const QJsonObject& meta):output(data),metadata(meta),columns(data.signalsList.size()){}
    QString read(const QString& path)
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly) || f.size()<=0 || f.size()>64*1024*1024)
            return "参考文件为空、无法读取或超过 64 MB";
        auto bytes=f.read(64*1024*1024+1);
        if (f.error()!=QFile::NoError || bytes.size()!=f.size() || bytes.contains('\0') || bytes.count('\n')>1500000)
            return "参考文件不是完整文本或超过检查上限";
        output.referenceDigest=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
        content=QString::fromUtf8(bytes).split('\n');
        if (path.endsWith(".req",Qt::CaseInsensitive)) return readReq();
        if (path.endsWith(".csv",Qt::CaseInsensitive)) return readCsv();
        return "请选择文本结果或数据表";
    }
};

// 工程数据表使用导出的名称、分量和单位定位。此处没有可供源求解器解析的请求号。
// 仅输出有明确物理含义的原生通道，不按位置、简称或近似单位猜列。
QString engineeringSignals(const NativeMotionDocument& input,const RigidResult& result,
                           Comparison& output,QSet<QString>& names)
{
    const bool csv=output.referencePath.endsWith(".csv",Qt::CaseInsensitive);
    if (!csv && (!output.referencePath.isEmpty() || !output.signalsList.isEmpty())) return {};
    QSet<QString> headers;
    if (csv) {
        QFile data(output.referencePath);
        if (!data.open(QIODevice::ReadOnly) || data.size()<=0 || data.size()>64*1024*1024)
            return "参考文件为空、无法读取或超过 64 MB";
        QString line;
        while (line.isEmpty() && !data.atEnd()) {
            const auto header=data.readLine(1024*1024+1);
            if (header.size()>1024*1024 || header.contains('\0')) return "参考表头无效或过长";
            line=QString::fromUtf8(header).trimmed();
        }
        const auto cells=csvFields(line);
        for (const auto& name:cells) headers.insert(name);
    }
    const bool haveRequests=!output.signalsList.isEmpty();
    const auto size=int(result.frames.size());
    QSet<QString> candidates;
    for (const auto& c:result.channels) {
        const bool body=c.sourceType=="bodies";
        const bool span=c.variable.startsWith("SpanTension_");
        const bool winch=c.variable.startsWith("CablePayout") || c.variable.startsWith("WinchPower");
        if (body) {
            if ((c.variable!="Position" && c.variable!="Velocity") || c.components!=3 ||
                c.unit!=(c.variable=="Position"?"mm":"mm/s")) continue;
        } else if (c.sourceType=="plantOutputs") {
            if (c.variable!="Value" || c.unit.isEmpty() || c.components!=1) continue;
        } else if (c.sourceType=="springs") {
            if ((c.variable!="StateLength" && c.variable!="StateRate" && c.variable!="ForceState" && c.variable!="ForceStateRate") || c.components!=1 || c.unit.isEmpty()) continue;
        } else if (c.sourceType=="pulleyCables") {
            if ((!span && !winch && c.variable!="TotalLength" && !c.variable.startsWith("PulleySlip_") &&
                !c.variable.startsWith("PulleyLoss_")) || c.components!=1 || c.unit.isEmpty()) continue;
        } else continue;
        const auto object=input.entity(c.sourceType,c.sourceId);
        const auto title=object.value("name").toString().trimmed();
        if (title.isEmpty() || title.contains('\r') || title.contains('\n') || object["isFixed"].toBool()) continue;
        const auto quantity=MxMotionUi::resultVariableLabel(c.sourceType,c.variable);
        if (quantity.isEmpty() || quantity==c.variable) continue;
        for (int k=0;k<c.components;++k) {
            Signal ch;
            ch.label=title+" · "+quantity;
            if (body) ch.label+=" "+QString("XYZ").mid(k,1);
            ch.unit=c.unit;
            const auto canonical=columnName(ch);
            auto header=canonical;
            if (QString("=+-@").contains(header.left(1))) header.prepend('\'');
            if (csv && !headers.contains(header)) continue;
            if (names.contains(canonical)) {
                if (candidates.contains(canonical)) return "输出通道重名，请为对象指定不同名称";
                if (haveRequests) continue;
            }
            if (int(c.values.size())!=size*c.components) return "输出通道缺少完整时程";
            if ((output.signalsList.size()+1)*qint64(size)>8000000)
                return "时程数据过多，请选择只包含所需列的参考表或缩短时间范围";
            ch.end=body?QStringLiteral("质心"):title;
            ch.values.reserve(size);
            for (size_t i=k;i<c.values.size();i+=c.components) {
                if (!std::isfinite(c.values[i])) return "本地曲线含无效数值";
                ch.values.append(c.values[i]);
            }
            output.signalsList.append(ch);
            names.insert(canonical);
            candidates.insert(canonical);
        }
    }
    if (csv && output.signalsList.isEmpty())
        return "参考表没有可匹配的结果。请先导出时程，核对对象名称、分量和单位";
    return {};
}

void calculate(Comparison& data,Signal& signal)
{
    if (signal.reference.size()!=data.seconds.size() || !signal.status.isEmpty()) return;
    double integral=0,scale=0;
    for (int i=0;i<data.seconds.size();++i) {
        const double value=signal.values[i],expected=signal.reference[i];
        const double difference=value-expected;
        if (std::abs(difference)>signal.maxDeviation) {
            signal.maxDeviation=std::abs(difference);
            signal.worstTime=data.seconds[i];
        }
        double weight=0.;
        if (i>0) weight+=.5*(data.seconds[i]-data.seconds[i-1]);
        if (i+1<data.seconds.size()) weight+=.5*(data.seconds[i+1]-data.seconds[i]);
        integral+=weight*difference*difference;
        scale+=weight*expected*expected;
    }
    const double span=data.seconds.last()-data.seconds.first();
    if (span>0 && std::isfinite(integral) && std::isfinite(scale)) {
        signal.referenceRms=std::sqrt(scale/span);
        signal.absoluteRms=std::sqrt(integral/span);
        // 近零参考分量不适合百分比。保留绝对量，不自动套用通用验收阈值。
        if (signal.referenceRms>1.e-10)
            signal.relativeRms=signal.absoluteRms/signal.referenceRms;
        signal.status="已对照";
    } else signal.status="时间跨度或数值尺度无效";
}
} // namespace

int Comparison::compared() const
{
    return std::count_if(signalsList.cbegin(),signalsList.cend(),
                         [](const Signal& ch){return ch.status==QStringLiteral("已对照");});
}

QJsonObject Comparison::report() const
{
    QJsonArray rows;
    for (const auto& ch:signalsList) {
        QJsonObject row{{"label",ch.label},{"unit",ch.unit},{"frame",ch.frame},{"axisMarkerId",ch.axisMarkerId},{"end",ch.end},
            {"request",ch.request},{"slot",ch.slot},{"status",ch.status},{"values",ch.values.size()},
            {"samples",ch.reference.size()}};
        if (ch.status=="已对照") {
            if (!ch.original.isEmpty()) {
                row["distribution"]="releaseLog";
                row["originalMaxDeviation"]=ch.originalMax;
                row["originalAbsoluteRms"]=ch.originalRms;
                if (ch.originalRelative>=0.) row["originalRelativeRms"]=ch.originalRelative;
            }
            row["maxDeviation"]=ch.maxDeviation;
            row["worstTime"]=ch.worstTime;
            row["absoluteRms"]=ch.absoluteRms;
            row["referenceRms"]=ch.referenceRms;
            if (ch.relativeRms>=0.) row["relativeRms"]=ch.relativeRms;
        }
        rows.append(row);
    }
    return {{"version",3},{"reactionBalance",releaseReport},{"complete",complete},{"frames",seconds.size()},{"localFrames",localFrames},
            {"localStride",localStride},{"interpolated",false},{"start",seconds.value(0)},
            {"end",seconds.value(seconds.size()-1)},{"source",QFileInfo(referencePath).fileName()},
            {"sha256",QString::fromLatin1(referenceDigest.toHex())},{"groups",rows},
            {"errors",QJsonArray::fromStringList(errors)},{"differences",QJsonArray::fromStringList(differences)}};
}

bool Comparison::saveCsv(const QString& path,QString& error) const
{
    if (!errors.isEmpty() || signalsList.isEmpty() || seconds.isEmpty()) {
        error=QStringLiteral("没有可导出的完整列，请检查结果");return false;
    }
    if ((!referencePath.isEmpty() && QFileInfo(referencePath)==QFileInfo(path)) ||
        (!releasePath.isEmpty() && QFileInfo(releasePath)==QFileInfo(path))) {
        error=QStringLiteral("请选择新文件，不能覆盖参考结果");return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {error=file.errorString();return false;}
    QByteArray headers="\xef\xbb\xbf";
    headers+=csvCell("时间 [s]").toUtf8();
    for (const auto& ch:signalsList) {
        const auto name=columnName(ch);
        if (!ch.original.isEmpty()) headers+=","+csvCell(name+" 原始复算").toUtf8();
        headers+=","+csvCell(ch.original.isEmpty()?name:name+" 按日志分配").toUtf8();
        if (ch.status=="已对照")
            headers+=","+csvCell(name+" 参考").toUtf8()+","+csvCell(name+" 差值").toUtf8();
    }
    headers+="\r\n";
    if (file.write(headers)!=headers.size()) {error=file.errorString();return false;}
    for (int i=0;i<seconds.size();++i) {
        auto line=decimal(seconds[i]).toLatin1();
        for (const auto& ch:signalsList) {
            if (!ch.original.isEmpty()) line+=","+decimal(ch.original[i]).toLatin1();
            line+=","+decimal(ch.values[i]).toLatin1();
            if (ch.status=="已对照")
                line+=","+decimal(ch.reference[i]).toLatin1()+","+decimal(ch.values[i]-ch.reference[i]).toLatin1();
        }
        line+="\r\n";
        if (file.write(line)!=line.size()) {error=file.errorString();return false;}
    }
    if (!file.commit()) {error=file.errorString();return false;}
    return true;
}

Comparison compareResults(const NativeMotionDocument& input,const RigidResult& result,const QString& reference,const QString& releaseLog)
{
    Comparison output;
    output.complete=result.complete();
    output.localFrames=int(result.frames.size());
    output.referencePath=reference;
    auto refuse=[&](const QString& message) {output.errors << message;return output;};
    if (result.frames.empty() || result.frames.size()>1000001) return refuse("没有可比较的时程或记录过长");
    for (const auto& frame:result.frames) {
        const double t=frame.seconds;
        if (!std::isfinite(t) || (!output.seconds.isEmpty() && t<=output.seconds.last()))
            return refuse("本地结果的时刻不完整或未严格递增");
        output.seconds << t;
    }
    if (!output.complete) {
        output.differences << QStringLiteral("本地求解提前终止，只保留有效帧");
        if (!reference.isEmpty()) return refuse("工况未完成，不能作为完整时程作对照");
    }
    if (!reference.isEmpty() && result.frames.size()<2) return refuse("时间对照至少需要两帧");
    const auto meta=input.root.value("modelMigration").toObject();
    const auto requests=meta.value("sourceRequests").toArray();
    QMap<QString,const ResultChannel*> channels;
    auto key=[](const QString& type,int id,const QString& name) {
        return type+"/"+QString::number(id)+"/"+name;
    };
    for (const auto& c:result.channels) {
        const auto code=key(c.sourceType,c.sourceId,c.variable);
        if (channels.contains(code)) channels[code]=nullptr;
        else channels[code]=&c;
    }
    QSet<QString> assignments;
    QSet<QString> names;
    for (const auto& requested:requests) {
        const auto item=requested.toObject();
        const auto cols=item.value("columns").toArray();
        if (cols.isEmpty() || cols.size()<item.value("fields").toArray().size())
            output.differences << QStringLiteral("%1 有尚未对应的输出分量").arg(item["name"].toString());
        const auto kind=requestKind(item.value("type").toString());
        if (kind==1 && !cols.isEmpty())
            output.differences << QStringLiteral("%1 的欧拉角未参加位置对照").arg(item["name"].toString());
        for (const auto& v:cols) {
            const auto row=v.toObject();
            const auto target=key(row["sourceType"].toString(),row["sourceId"].toInt(-1),row["variable"].toString());
            const auto* c=channels.value(target);
            const int index=row["component"].toInt(-1);
            const auto label=row["label"].toString();
            const auto unit=row["unit"].toString();
            if (!c || index<0 || index>=c->components || c->unit!=unit ||
                c->values.size()!=result.frames.size()*c->components) {
                output.differences << QStringLiteral("%1 缺少完整时程或单位不一致").arg(label);continue;
            }
            if ((output.signalsList.size()+1)*qint64(output.seconds.size())>8000000)
                return refuse("对照列和帧数过多，请减少输出请求或缩短时间范围");
            Signal ch;
            ch.kind=kind;
            if (kind>=1 && kind<=4) {
                ch.sourceI=item.value("i").toString().toInt();
                ch.sourceJ=item.value("j").toString().toInt();
            }
            ch.rawTableValue=c->sourceType=="plantOutputs" && input.entity("plantOutputs",c->sourceId).contains("tableFunction");
            ch.request=item.value("requestId").toInt();
            ch.slot=row["slot"].toInt();
            ch.end=row["end"].toString();
            ch.label=label;
            ch.unit=unit;
            const auto factor=row["factor"].toDouble();
            if (c->sourceType=="joints" && (c->variable=="ReactionForce" || c->variable=="ReactionTorque")) {
                ch.hinge=c->sourceId;ch.component=index;ch.moment=c->variable=="ReactionTorque";ch.factor=factor;
            }
            ch.frame=row["frame"].toString();
            const bool local=c->sourceType=="markerLoads" &&
                (c->variable=="ReferenceForce" || c->variable=="ReferenceTorque");
            if (local) {
                const int id=row["axisMarkerId"].toInt(-1);
                const auto load=input.entity("markerLoads",c->sourceId);
                if (id<0 || load.value("axisMarkerId").toInt(-1)!=id || input.entity("markers",id).isEmpty() ||
                    (ch.end!="I" && ch.end!="J") || factor!=(ch.end=="I"?1.:-1.))
                    return refuse("载荷的参考坐标系或作用端已改变，请重新核对原始输出");
                ch.axisMarkerId=id;
            }
            if (ch.frame!=(local?"load":"world") || (factor!=1. && factor!=-1.))
                return refuse("通道坐标系或作用端不明确");
            const auto slot=QString::number(ch.request)+"/"+QString::number(ch.slot);
            if (ch.request>0 && assignments.contains(slot))
                return refuse("存在多个指向同一结果分量的请求，无法确定来源");
            assignments.insert(slot);
            if (names.contains(columnName(ch))) return refuse("结果列重名，请为测量选择不同名称");
            names.insert(columnName(ch));
            for (size_t i=index;i<c->values.size();i+=c->components) {
                if (!std::isfinite(c->values[i])) return refuse("本地曲线含无效数值");
                ch.values << c->values[i]*factor;
            }
            output.signalsList << ch;
        }
    }
    if (!meta.isEmpty()) {
        const auto issue=engineeringSignals(input,result,output,names);
        if (!issue.isEmpty()) return refuse(issue);
    }
    if (output.signalsList.isEmpty()) return refuse("没有可对应的结果请求。无请求的运动体与绳路请使用时程表对照");
    if (!releaseLog.isEmpty() && reference.isEmpty()) return refuse("选择参考结果后才能按日志核对反力");
    if (!reference.isEmpty()) {
        auto error=Reader(output,meta).read(reference);
        if (!error.isEmpty()) {
            for (auto& ch:output.signalsList) ch.reference.clear();
            return refuse(error);
        }
        if (!releaseLog.isEmpty()) {
            const auto reason=balanceHingeReactions(input,result,releaseLog,output);
            if (!reason.isEmpty()) return refuse(reason);
            output.differences << QStringLiteral("反力按所选日志的停用方程重新分配，模型、驱动力和原始结果均未变更。导出时程同时包含原值。");
        }
        for (auto& ch:output.signalsList) {
            if (!ch.original.isEmpty()) {
                auto raw=ch;
                raw.values=ch.original;
                calculate(output,raw);
                ch.originalMax=raw.maxDeviation;ch.originalRms=raw.absoluteRms;ch.originalRelative=raw.relativeRms;
            }
            calculate(output,ch);
            if (ch.status!="已对照") output.differences << ch.label+"  "+ch.status;
        }
        if (!output.compared()) return refuse("没有请求与参考文件对应，请核对名称、类型和单位");
        output.hasReference=true;
    }
    return output;
}
} // namespace MxMotionExt::Migration
