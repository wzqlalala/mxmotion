#include "Physics/TireDynamics.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTextStream>
#include <QLocale>
#include <QCryptographicHash>
#include <QSet>
#include <cmath>

namespace MxVehiclePlugin {
namespace {
bool readBytes(const QString& path,QByteArray& bytes,QString& error) {
    error.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {error=file.errorString();return false;}
    if (file.size()>16*1024*1024) {error="文件超过 16 MiB，请先裁剪至所需数据。";return false;}
    bytes=file.readAll();
    if (file.error()!=QFile::NoError) {error=file.errorString();return false;}
    return true;
}

bool parseRows(const QByteArray& bytes,const QString& header,int columns,QJsonArray& out,QString& error) {
    const auto lines=QString::fromUtf8(bytes).split('\n');
    QJsonArray data;
    bool first=true;
    for (int i=0;i<lines.size();++i) {
        const auto text=lines[i].trimmed();
        if (text.isEmpty() || text.startsWith('#')) continue;
        if (first) {
            if (text!=header) {error=QString("首行应为 %1，请检查列名和单位。").arg(header);return false;}
            first=false;
            continue;
        }
        auto cells=text.split(',');
        if (cells.size()!=columns) {error=QString("第 %1 行列数应为 %2。").arg(i+1).arg(columns);return false;}
        QJsonArray row;
        for (const auto& c:cells) {
            bool ok=false;
            const double value=c.trimmed().toDouble(&ok);
            if (!ok || !std::isfinite(value)) {error=QString("第 %1 行有无效数值。").arg(i+1);return false;}
            row.append(value);
        }
        if (columns==2 && !data.isEmpty() && row[0].toDouble()<=data.last().toArray()[0].toDouble()) {
            error=QString("第 %1 行横坐标未严格递增。").arg(i+1);return false;
        }
        data.append(row);
        if (data.size()>200000) {error="数据超过 20 万行，请缩小范围。";return false;}
    }
    if (data.size()<2) {error="至少需要两行有效数据。";return false;}
    out=data;
    return true;
}

QString signature(const QByteArray& b) {
    return QString::fromLatin1(QCryptographicHash::hash(b,QCryptographicHash::Sha256).toHex());
}

QString referenceHeader(const QString& sweep,const QString& output) {
    for (const auto& f:tireFields()) if (f.variable==output)
        return tireSweepHeader(sweep)+","+output+"_"+QString(f.unit).replace("·","").replace("°","deg").replace("/","_");
    return {};
}

QString number(double x) { return QString::number(x,'g',17); }

QSet<QString> materialKeys(bool detailed) {
    const auto defaults=defaultTireParameters(detailed);
    const auto keys=defaults.keys();
    QSet<QString> out(keys.begin(),keys.end());
    out.insert("verticalCurve");
    if (detailed) out.unite({"tractionCurve","twistCurve","sideCurve"});
    return out;
}
}

QString tireCurveHeader(const QString& mode,const QString& variable) {return referenceHeader(mode,variable);}

bool readTireCurve(const QString& path,const QString& sweep,const QString& output,QJsonArray& rows,QString& error) {
    QByteArray file;
    const auto header=referenceHeader(sweep,output);
    if (header.isEmpty()) {error="请选择试验类型和输出列。";return false;}
    return readBytes(path,file,error) && parseRows(file,header,2,rows,error);
}

bool RoadSurface::exportCsv(const QString& path,QString& error) const {
    error.clear();
    if(nodes.empty() || columns<2){error="没有可保存的道面采样点。";return false;}
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)){error=file.errorString();return false;}
    QTextStream out(&file);
    out.setCodec("UTF-8");out.setLocale(QLocale::c());
    out<<"station_mm,lateral_mm,height_mm,world_x_mm,world_y_mm,world_z_mm,nx,ny,nz\r\n";
    for(const auto& sample:nodes) {
        out<<number(sample.station)<<','<<number(sample.lateral)<<','<<number(sample.height);
        for(double v:sample.point)out<<','<<number(v);
        for(double v:sample.normal)out<<','<<number(v);
        out<<"\r\n";
    }
    out.flush();
    if(out.status()!=QTextStream::Ok || !file.commit()){error=file.errorString();return false;}
    return true;
}

bool readRoadFile(const QString& path,VehicleEntity& road,QString& error) {
    auto copy=road;
    const bool grid=road.subType=="Grid";
    if (!grid && road.subType!="Profile") {error="请先指定纵向不平度或三维高程网格。";return false;}
    QByteArray file;
    QJsonArray values;
    if (!readBytes(path,file,error) || !parseRows(file,grid?"x_mm,y_mm,z_mm":"station_mm,height_mm",grid?3:2,values,error))
        return false;
    copy.params["samples"]=values;
    if (!inspectRoad(copy,error)) return false;
    copy.externalFilePath=QFileInfo(path).fileName();
    copy.params["sourceSha256"]=signature(file);
    road=copy;
    return true;
}

bool readTireFile(const QString& path,VehicleEntity& tire,QString& error) {
    QByteArray file;
    if (!readBytes(path,file,error)) return false;
    QJsonParseError parse;
    const auto root=QJsonDocument::fromJson(file,&parse).object();
    if (parse.error!=QJsonParseError::NoError || root.value("format")!="MxTire/1") {
        error="仅支持 MxTire/1 参数文件，请导出当前参数作为模板。";return false;
    }
    for (const auto& key:root.keys()) if (key!="format" && key!="model" && key!="parameters") {
        error="未识别的字段 "+key;return false;
    }
    const auto model=root.value("model").toString();
    if (model!="Linear" && model!="Combined") {error="不支持轮胎类型 "+model;return false;}
    const auto allowed=materialKeys(model=="Combined");
    const auto values=root.value("parameters").toObject();
    const auto defaults=defaultTireParameters(model=="Combined");
    for (const auto& k:values.keys()) {
        if (!allowed.contains(k)) {error="当前模型不支持参数 "+k;return false;}
        if (k.endsWith("Curve") && !values.value(k).isArray()) {error=k+" 应填写为两列曲线点。";return false;}
    }
    for (const auto& k:defaults.keys()) if (!values.value(k).isDouble()) {error="缺少数值参数 "+k;return false;}
    auto copy=tire;
    copy.subType=model;
    for (const auto& k:materialKeys(true)) copy.params.remove(k);
    for (const auto& k:values.keys()) copy.params[k]=values[k];
    auto isolated=copy;
    isolated.params["roadId"]=0;
    if (!inspectTire(isolated,{},error)) return false;
    copy.externalFilePath=QFileInfo(path).fileName();
    copy.params["sourceSha256"]=signature(file);
    tire=copy;
    return true;
}

bool writeTireFile(const QString& path,const VehicleEntity& tire,QString& error) {
    auto copy=tire;copy.params["roadId"]=0;
    if (!inspectTire(copy,{},error)) return false;
    auto values=defaultTireParameters(tire.subType=="Combined");
    for (const auto& key:materialKeys(tire.subType=="Combined"))
        if (tire.params.contains(key)) values[key]=tire.params[key];
    const auto bytes=QJsonDocument(QJsonObject{{"format","MxTire/1"},{"model",tire.subType},{"parameters",values}}).toJson();
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes)!=bytes.size() || !out.commit()) {
        error=out.errorString();return false;
    }
    return true;
}

bool TireTestResult::exportCsv(const QString& path,const TireTest& t,QString& error) const {
    if (samples.size()!=x.size() || x.isEmpty() || outputIndex<0 || outputIndex>=fields.size()) {
        error="请先完成单轮试验。";return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {error=file.errorString();return false;}
    QTextStream stream(&file);
    stream.setCodec("UTF-8");stream.setGenerateByteOrderMark(true);stream.setLocale(QLocale::c());
    stream<<"# "<<QString(description).replace('\n',' ').replace('\r',' ')<<"\r\n"
          <<"# "<<t.output<<" fit=["<<number(t.fitFrom)<<","<<number(t.fitTo)<<"]"
          <<" slope="<<(fitCount>1?number(slope):QString("NA"))<<" reference_slope="<<(referenceFitCount>1?number(referenceSlope):QString("NA"))
          <<" rmse="<<(comparisonCount?number(rmse):QString("NA"))<<" max_abs_error="<<(comparisonCount?number(maxError):QString("NA"))
          <<"\r\n"<<tireSweepHeader(t.sweep);
    for (const auto& f:fields) stream<<','<<f.variable<<" ["<<f.unit<<"]";
    stream<<",reference_"<<t.output<<",difference_"<<t.output<<"\r\n";
    int seg=0;
    for (int i=0;i<x.size();++i) {
        stream<<number(x[i]);
        for (const auto v:samples[i]) stream<<','<<number(v);
        while (seg+2<t.reference.size() && t.reference[seg+1].toArray()[0].toDouble()<x[i]) ++seg;
        if (seg+1<t.reference.size()) {
            const auto a=t.reference[seg].toArray(),b=t.reference[seg+1].toArray();
            const double x0=a[0].toDouble(),x1=b[0].toDouble();
            if (x[i]>=x0 && x[i]<=x1) {
                const double ref=a[1].toDouble()+(x[i]-x0)*(b[1].toDouble()-a[1].toDouble())/(x1-x0);
                stream<<','<<number(ref)<<','<<number(samples[i][outputIndex]-ref)<<"\r\n";
                continue;
            }
        }
        stream<<",,\r\n";
    }
    stream.flush();
    if (stream.status()!=QTextStream::Ok || !file.commit()) {error=file.errorString();return false;}
    return true;
}
}
