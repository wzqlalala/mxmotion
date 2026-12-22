#pragma execution_character_set("utf-8")
#include "TrialAircraft.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTextStream>
#include <cmath>
#include <algorithm>

namespace MxMotionExt::Trial::Air {
QString Unit::label() const {
    QString s=symbol;
    return s.replace("deg","°").replace("*","·").replace("^2","²").replace("^3","³");
}
QString Unit::format(double v,int digits) const {
    return QString::number(v*multiplier,'g',digits);
}
Unit display(const std::string& key,const std::string& unit) {
    if(unit=="rad") return {"deg",180./3.14159265358979323846};
    if(unit=="rad/s") return {"deg/s",180./3.14159265358979323846};
    if(unit=="Pa") return key=="dynamic_Pa"||key=="delta_Pa"?Unit{"kPa",.001}:Unit{"MPa",1.e-6};
    if(unit=="m^2" && key!="doorArea_m2") return {"mm^2",1.e6};
    if(unit=="m^3") return {"L",1.e3};
    if(unit=="N/m") return {"N/mm",.001};
    if(unit=="N*s/m") return {"N*s/mm",.001};
    if(unit=="s" && key=="step_s")return {"ms",1.e3};
    if(unit=="m" && (key=="trimStroke_m" || key=="maxStroke_m" || key=="latchGap_m" ||
        key=="sealDepth_m" || key=="roadHeight_m" || key=="seal_m" || key=="latch_m" ||
        key=="peakStroke_m" || key=="margin_m" || key=="compression_m" ||
        key.find("stroke_m")!=std::string::npos || key.find("deflection_m")!=std::string::npos ||
        key.find("road_m")!=std::string::npos)) return {"mm",1.e3};
    return {text(unit),1.};
}
QString caption(const Column& c) {
    auto u=display(c.key,c.unit).label();
    return text(c.title)+(u.isEmpty()?QString():" ("+u+")");
}
QStringList choices(const Field& f) {
    if(f.member==&Parameters::autoCharge) return {"直接给定","按静行程反算"};
    if(f.member==&Parameters::roadType) return {"平道","单个凸包或凹坑","连续波浪"};
    if(f.member==&Parameters::doorOrder) return {"先开后关","先关后开"};
    if(f.member==&Parameters::closeAfterLock) return {"保持打开","自动关闭"};
    return {};
}
QString parameterText(const Field& f,const Parameters& p) {
    const auto list=choices(f);
    if(!list.isEmpty())return list.value(int(p.*f.member));
    const auto u=display(f.key,f.unit);
    return (u.format(p.*f.member,12)+" "+u.label()).trimmed();
}
bool relevant(const Field& f,Study s,const Parameters& p) {
    if(!f.applies(s))return false;
    if(f.member==&Parameters::precharge_Pa)return p.autoCharge==0;
    if(f.member==&Parameters::trimStroke_m)return p.autoCharge!=0;
    if(f.member==&Parameters::roadStart_m||f.member==&Parameters::roadHeight_m||f.member==&Parameters::roadPeriod_m)
        return p.roadType!=0;
    if(f.member==&Parameters::doorClose_s && s!=Study::DoorCycle)return p.closeAfterLock!=0;
    return true;
}
QJsonObject Plan::encode() const {
    QJsonObject values;
    for(const auto& f:fields())values.insert(text(f.key),p.*f.member);
    return {{"version",1},{"study",text(studyKey(study))},{"parameters",values}};
}
bool Plan::read(const QJsonObject& object,Plan& dest,QString& error,bool hasCharacteristic) {
    Plan next;
    if(object.value("version").toDouble()!=1. || !object.value("parameters").isObject() ||
       !findStudy(object.value("study").toString().toStdString(),next.study)){
        error="航空方案的版本或试验类型无效。";return false;
    }
    const auto values=object.value("parameters").toObject();
    if(values.isEmpty()){error="方案中没有参数。";return false;}
    for(auto it=values.begin();it!=values.end();++it) {
        const auto* f=field(it.key().toStdString());
        if(!f){error="方案包含当前版本无法识别的参数。";return false;}
        const double v=it.value().toDouble();
        if(!it.value().isDouble() || !std::isfinite(v) || v<f->minSI || v>f->maxSI ||
           (f->integer() && std::floor(v)!=v)) {
            error=text(f->title)+"超出允许范围或格式无效。";return false;
        }
        next.p.*f->member=v;
    }
    // 两腔总容积校验由随附的完整支柱特性执行，旧方案仍按原工况校验。
    if(!hasCharacteristic) {
        auto issue=validate(next.study,next.p);
        if(issue) {error=text(issue.message);return false;}
    }
    dest=next;error.clear();return true;
}
QString exampleDirectory() {
    const auto root=QCoreApplication::applicationDirPath();
    for(const auto* sub:{"../docs/examples/aircraft","docs/examples/aircraft"}) {
        const QDir folder(QDir(root).absoluteFilePath(sub));
        if(folder.exists() && !folder.entryList({"*.aircraft.json"},QDir::Files).isEmpty())
            return folder.canonicalPath();
    }
    return {};
}
QString planFilter(){return "航空方案 (*.aircraft.json);;JSON 文件 (*.json)";}
bool loadPlan(const QString& path,Plan& dest,QString& error) {
    QFile in(path);
    if(!in.open(QFile::ReadOnly)){error=in.errorString();return false;}
    if(in.size()>1024*1024){error="文件过大，请选择航空方案文件。";return false;}
    QJsonParseError parse;
    const auto doc=QJsonDocument::fromJson(in.readAll(),&parse);
    if(parse.error!=QJsonParseError::NoError||!doc.isObject()){
        error="无法读取航空方案，请检查文件内容。";return false;
    }
    return Plan::read(doc.object(),dest,error);
}
namespace {
template<class Writer> bool write(const QString& path,QString& error,Writer writer) {
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)){error=file.errorString();return false;}
    QTextStream stream(&file);
    stream.setCodec("UTF-8");
    stream.setGenerateByteOrderMark(true);
    stream.setLocale(QLocale::c());
    writer(stream);
    stream.flush();
    if(stream.status()!=QTextStream::Ok || file.error()!=QFile::NoError || !file.commit()) {
        error="未能保存文件。"+file.errorString();return false;
    }
    error.clear();return true;
}
QString stateName(Study t) {
    return t==Study::Trim?"支点名称":t==Study::Shimmy?"判定":"当前动作";
}
QString csvCell(QString s) {
    return "\""+s.replace("\"","\"\"")+"\"";
}
}
bool savePlan(const QString& path,const Plan& v,QString& error) {
    return write(path,error,[&](QTextStream& out){out<<QString::fromUtf8(QJsonDocument(v.encode()).toJson());});
}
bool saveCsv(const QString& path,const Run& run,QString& error) {
    const auto& r=run.result;
    if(r.rows.empty()){error="没有可导出的结果。";return false;}
    return write(path,error,[&](QTextStream& out){
        const bool trim=r.study==Study::Trim;
        const std::size_t first=trim?1:0;
        if(!r.labels.empty())out<<csvCell(stateName(r.study))<<",";
        std::vector<Unit> units;
        for(std::size_t j=first;j<r.columns.size();++j) {
            if(j!=first) out<<",";
            const auto& c=r.columns[j];
            out<<csvCell(caption(c));units.push_back(display(c.key,c.unit));
        }
        out<<QStringLiteral(",计算状态\r\n");
        const QString state=csvCell(r.complete?"完成":"中止 · "+text(r.issue.message));
        for(std::size_t i=0;i<r.rows.size();++i){
            if(!r.labels.empty()) out<<csvCell(text(r.labels[i]))<<",";
            for(std::size_t j=first;j<r.columns.size();++j){
                if(j!=first)out<<",";
                out<<units[j-first].format(r.rows[i][j],16);
            }
            out<<","<<state<<"\r\n";
        }
    });
}
bool saveReport(const QString& path,const Run& run,const Run* older,const QByteArray& plot,QString& error) {
    const auto& r=run.result;
    if(r.rows.empty()){error="没有可生成报告的结果。";return false;}
    if(older&&older->result.study!=r.study)older=nullptr;
    return write(path,error,[&](QTextStream& o){
        const auto heading=text(studyTitle(r.study));
        o<<"<!doctype html><html lang='zh-CN'><meta charset='utf-8'><title>"<<heading
         <<QString::fromUtf8("试验报告</title><style>body{font:15px/1.65 'Microsoft YaHei',sans-serif;color:#182c3f;max-width:960px;margin:3em auto;padding:0 2em}"
          "h1{border-bottom:2px solid #236894}h2{font-size:19px;margin-top:1.5em}table{width:100%;border-collapse:collapse}"
          "th,td{padding:.4em .7em;text-align:left;border-bottom:1px solid #becbd4}th{background:#eef4f8}"
          "tr,img{break-inside:avoid}img{max-width:100%}table{font-variant-numeric:tabular-nums}h2{break-after:avoid}"
          "@page{size:A4;margin:16mm}@media print{body{margin:0;padding:0;font-size:11pt}}</style><body>"
          "<h1>")<<heading<<QString::fromUtf8("试验报告</h1><p>MxSim.Motion　·　")
         <<(r.complete?QString::fromUtf8("计算完成"):QString::fromUtf8("计算中止，以下为中止前的有效数据"))<<"</p>";
        if(r.issue)o<<"<p>"<<text(r.issue.message).toHtmlEscaped()<<"</p>";
        o<<"<p>"<<text(scope(r.study))<<"</p>";
        if(r.study==Study::Drop || r.study==Study::Landing || r.study==Study::Taxi)
            o<<QString::fromUtf8("<p>动载峰值按内部积分步计算。曲线和数据表采用输出采样点。</p>");
        o<<QString::fromUtf8("<h2>主要结果</h2><table><tr><th>指标</th><th>本次</th>");
        if(older)o<<QString::fromUtf8("<th>上次</th><th>变化量</th>");
        o<<"</tr>";
        for(const auto& m:r.metrics){
            const auto u=display(m.quantity.key,m.quantity.unit);
            o<<"<tr><td>"<<caption(m.quantity)<<"</td><td>"<<u.format(m.value)<<"</td>";
            if(older) {
                auto& list=older->result.metrics;
                const auto prev=std::find_if(list.begin(),list.end(),[&](const Metric& v){return v.quantity.key==m.quantity.key;});
                if(prev==list.end())o<<QString::fromUtf8("<td>—</td><td>—</td>");
                else o<<"<td>"<<u.format(prev->value)<<"</td><td>"<<u.format(m.value-prev->value)<<"</td>";
            }
            o<<"</tr>";
        }
        o<<"</table>";
        if(!plot.isEmpty())o<<QString::fromUtf8("<h2>所选曲线</h2><img alt='试验曲线' src='data:image/png;base64,")<<plot.toBase64()<<"'>";
        if(r.study==Study::Trim) {
            o<<QString::fromUtf8("<h2>支承分配</h2><table><tr><th>支点</th>");
            for(const auto key:{"wheels","ground_N","wheel_N","stroke_m","charge_Pa","margin_m"})
                o<<"<th>"<<caption(r.columns[r.index(key)])<<"</th>";
            o<<"</tr>";
            for(std::size_t i=0;i<r.rows.size();++i) {
                o<<"<tr><td>"<<text(r.labels[i])<<"</td>";
                for(const auto key:{"wheels","ground_N","wheel_N","stroke_m","charge_Pa","margin_m"}) {
                    const auto j=r.index(key);
                    o<<"<td>"<<display(key,r.columns[j].unit).format(r.rows[i][j],6)<<"</td>";
                }
                o<<"</tr>";
            }
            o<<"</table>";
        }
        if(!r.events.empty()){
            o<<QString::fromUtf8("<h2>事件</h2><table><tr><th>全局时间 (s)</th><th>状态</th></tr>");
            for(auto& e:r.events)o<<"<tr><td>"<<QString::number(e.time_s,'g',10)<<"</td><td>"<<text(e.name).toHtmlEscaped()<<"</td></tr>";
            o<<"</table>";
        }
        o<<QString::fromUtf8("<h2>试验条件</h2><table><tr><th>分组</th><th>参数</th><th>本次</th>");
        if(older)o<<QString::fromUtf8("<th>上次</th>");
        o<<"</tr>";
        for(auto& f:fields()) {
            const bool current=relevant(f,r.study,run.plan.p);
            const bool prev=older&&relevant(f,r.study,older->plan.p);
            if(!current&&!prev)continue;
            o<<"<tr><td>"<<text(f.group)<<"</td><td>"<<text(f.title)<<"</td><td>"<<(current?parameterText(f,run.plan.p):QString::fromUtf8("—"))<<"</td>";
            if(older)o<<"<td>"<<(prev?parameterText(f,older->plan.p):QString::fromUtf8("—"))<<"</td>";
            o<<"</tr>";
        }
        o<<QString::fromUtf8("</table><p>参数化工程模型。结果用于方案比较，型号评估须用相应试验数据校核。</p></body></html>");
    });
}
}  // namespace MxMotionExt::Trial::Air
