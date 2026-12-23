#include "MotionMigration_p.h"
#include "MotionDependencies.h"
#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTextCodec>
#include <algorithm>

namespace MxMotionExt::Migration {

QString unquote(QString s)
{
    s = s.trimmed();
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') ||
                         (s.front() == '\'' && s.back() == '\'')))
        s = s.mid(1,s.size()-2);
    return s.trimmed();
}

QString normalized(const QString& key)
{
    const QString k = unquote(key).toLower();
    static const QRegularExpression digits("^0+(?=[0-9]+$)");
    return QString(k).remove(digits);
}

QString modelPath(const QString& key, const QString& parent)
{
    QString path = unquote(key);
    if (path.isEmpty() || path.startsWith('.'))
        return path;
    return parent + "." + path;
}

QString shortName(const QString& path)
{
    return path.section('.',-1);
}

QStringList splitList(const QString& text, const QString& delimiters)
{
    QStringList result;
    int depth=0, start=0;
    QChar quote;
    for (int i=0;i<text.size();++i) {
        const QChar c=text[i];
        if (!quote.isNull()) {
            if (c==quote) quote=QChar();
        } else if (c=='"' || c=='\'') quote=c;
        else if (c=='(' || c=='{' || c=='[') ++depth;
        else if (c==')' || c=='}' || c==']') --depth;
        else if (depth==0 && delimiters.contains(c)) {
            result << text.mid(start,i-start).trimmed();
            start=i+1;
        }
    }
    result << text.mid(start).trimmed();
    return result;
}

bool number(QString s, double& value, double angleUnit)
{
    s = unquote(s);
    double factor=1;
    if (angleUnit>0) {
        factor=angleUnit;
        if (s.endsWith('D', Qt::CaseInsensitive)) { s.chop(1); factor=std::acos(-1.)/180.; }
        else if (s.endsWith('R', Qt::CaseInsensitive)) { s.chop(1); factor=1; }
    }
    static const QRegularExpression exponent("([0-9.])[dD]([+-]?[0-9]+)$");
    s.replace(exponent, "\\1E\\2");
    bool ok=false;
    value=s.toDouble(&ok)*factor;
    return ok && std::isfinite(value);
}

void Entry::issue(const QString& message, bool blocking)
{
    if (!notes.contains(message)) notes << message;
    if (blocking) level=Level::Blocked;
    else if (level!=Level::Blocked) level=Level::Warning;
}

void Entry::bind(const QString& kind, int id)
{
    targets << kind + "/" + QString::number(id);
    if (level==Level::Recorded) level=Level::Imported;
}

QString Entry::status() const
{
    switch (level) {
    case Level::Blocked: return QStringLiteral("需处理");
    case Level::Warning: return QStringLiteral("有差异");
    case Level::Imported: return QStringLiteral("已映射");
    case Level::Recorded: return QStringLiteral("已记录");
    }
    return {};
}

QString Entry::title() const
{
    const QString title=titleFor(type);
    if (!sourceLabel.isEmpty()) return title+QStringLiteral("  ")+sourceLabel;
    if (key.isEmpty() || key==type || type=="DATASET" || type=="OUTPUT_NAME" || type=="TITLE") return title;
    bool numeric=false;
    key.toLongLong(&numeric);
    return numeric ? title : title + QStringLiteral("  ") + shortName(key);
}

QString titleFor(const QString& type)
{
    static const QMap<QString,QString> names{
        {"TITLE","模型标题"},{"UNITS","单位制"},{"PART","部件"},{"MARKER","标记点"},
        {"JOINT","运动副"},{"JPRIM","基本约束"},{"ACCGRAV","重力"},{"MOTION","驱动"},{"REQUEST","结果请求"},
        {"CONTACT","接触"},{"BUSHING","衬套"},{"SFORCE","单分量载荷"},{"VFORCE","矢量力"},
        {"GFORCE","六分量载荷"},{"VTORQUE","矢量力矩"},{"SPRINGDAMPER","弹簧阻尼器"},{"GRAPHICS","几何"},
        {"OUTPUT","输出设置"},{"RESULTS","结果文件"},{"END","文件结束"},{"VARIABLE","变量"},{"DIFF","微分方程"},
        {"IC","初始条件设置"},{"ARRAY","数组"},{"EQUILIBRIUM","静力平衡设置"},
        {"PINPUT","系统输入"},{"POUTPUT","系统输出"},{"SPLINE","插值曲线"},
        {"GCON","通用约束"},{"SIMULATE","求解工况"},{"SIM","求解工况"},{"MODEL","模型"},
        {"DATASET","求解模型"},{"MASS","质量属性"},{"DEFAULTS","建模参考系"},
        {"CAB_ROUTE","绳路"},{"CAB_ANCHOR","绳端"},{"CAB_PULLEY","滑轮"},{"CAB_PROFILE","轮槽"},
        {"SOURCE_COMMANDS","关联命令"},{"CAB_CREATE","线缆建模"},{"CAB_SYSTEM","线缆系统"},
        {"OUTPUT_NAME","结果文件名"},{"FIELD","矩阵场力"},{"COUPLER","运动耦合"},
        {"GEAR","齿轮传动"},{"FLEX_BODY","柔性体"},{"DESIGN","设计变量"},{"EXTERNAL","外部调用"},
        {"MEASURE","测量"},{"SCRIPT","分析脚本"},{"UPDATE","修改参数"},{"INTEGRATOR","积分设置"},
        {"VELOCITY","初始速度"},{"INCOMPLETE","未完成命令"},{"MASS_PROPERTIES","质量属性"},
        {"DEPENDENCY","外部依赖"},{"INSTANCE","专业组件"},{"INSTANCE_VALUE","组件参数"},{"FLOATING","浮动标记点"},
        {"GUARD","分支条件"},{"SKIPPED","跳过的命令"},{"CAD_RESOURCE","几何附件"},
        {"STYLE","显示设置"},{"MATERIAL","材料"},{"COMMENT","注释"},{"STOP","分析结束"}
    };
    return names.value(type,type);
}

void checkFields(Entry& row, const QString& allowed)
{
    const auto known=allowed.split(' ',QString::SkipEmptyParts);
    QStringList missing;
    for (auto it=row.fields.cbegin();it!=row.fields.cend();++it)
        if (!known.contains(it.key())) missing << it.key();
    if (!missing.isEmpty()) {
        for (const auto& key:missing) if (!row.unmapped.contains(key)) row.unmapped << key;
        row.issue(QStringLiteral("参数尚未转换，请核对 %1").arg(missing.join("、")));
    }
}

void checkFlags(Entry& row, const QString& allowed)
{
    const auto known=allowed.split(' ',QString::SkipEmptyParts);
    for (const auto& s:row.flags)
        if (!known.contains(s)) {
            if (!row.unmapped.contains(s)) row.unmapped << s;
            row.issue(QStringLiteral("未识别选项 %1").arg(s.left(100)));
        }
}

void putField(Entry& row, const QString& name, const QString& value)
{
    const QString key=name.trimmed().toUpper();
    if (row.fields.contains(key)) {
        if (!row.unmapped.contains(key)) row.unmapped << key;
        row.issue(QStringLiteral("参数 %1 重复，请核对最终取值").arg(key));
    }
    row.fields[key]=value.trimmed();
}

bool fingerprint(const QString& path, InputFile& file, QString& error)
{
    QFile f(path);
    const QFileInfo info(f);
    if (!info.isFile() || info.size()<=0 || !f.open(QIODevice::ReadOnly)) {
        error=QStringLiteral("文件缺失、为空或无法读取，请重新选择 %1").arg(info.fileName());
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f) || f.error()!=QFile::NoError || f.pos()!=info.size()) {
        error=QStringLiteral("未能完整读取文件，请检查后重试");
        return false;
    }
    file={info.absoluteFilePath(),hash.result(),info.fileName()};
    return true;
}

static bool inside(const QString& base, const QString& path)
{
    if (base.isEmpty() || path.isEmpty()) return false;
    const QString rel=QDir(base).relativeFilePath(path);
    return !QDir::isAbsolutePath(rel) && rel!=".." && !rel.startsWith("../");
}

bool safeReference(const QString& baseFile, const QString& root, const QString& ref,
                   QString& resolved, QString& reason)
{
    const QString name=QDir::fromNativeSeparators(unquote(ref));
    if (name.isEmpty() || name.contains(':') || name.startsWith('/') ||
        name.split('/').contains("..") || name.contains(QChar::Null)) {
        reason=QStringLiteral("引用超出所选目录，请另选本地文件");
        return false;
    }
    QStringList bases{QFileInfo(baseFile).absolutePath()};
    if (!root.isEmpty()) bases << root;
    QStringList matches;
    for (const auto& b:bases) {
        const auto canonicalRoot=QDir(b).canonicalPath();
        const QFileInfo info(QDir(b).filePath(name));
        const auto canonical=info.canonicalFilePath();
        if (!canonical.isEmpty() && inside(canonicalRoot,canonical) && info.isFile()
                && !matches.contains(canonical,Qt::CaseInsensitive))
            matches << canonical;
    }
    if (matches.size()!=1) {
        reason=matches.isEmpty()?QStringLiteral("找不到 %1，请补齐引用目录").arg(name)
                                :QStringLiteral("多个目录含同名文件 %1，请明确选择").arg(name);
        return false;
    }
    resolved=matches.first();
    return true;
}

int Preview::problemCount(bool blocking) const
{
    int count=blocking?errors.size():warnings.size();
    for (const Entry& r:records)
        if (r.level==(blocking?Level::Blocked:Level::Warning)) ++count;
    return count;
}

bool Preview::canImport() const
{
    return !reviewOnly && !document.root.isEmpty() && !problemCount(true);
}

bool Preview::unchanged(QString& error) const
{
    if (reviewOnly) {error=QStringLiteral("草稿仅供查看，请重新选择原件");return false;}
    for (const InputFile& f:inputs) {
        InputFile now;
        if (!fingerprint(f.path,now,error)) return false;
        if (now.digest!=f.digest) {
            error=QStringLiteral("%1 已更改，请重新检查").arg(f.label);
            return false;
        }
    }
    return true;
}

namespace {
QString safeText(const QString& text)
{
    if (text.isEmpty()) return {};
    static const QRegularExpression path(R"((?:[a-zA-Z]:[\\/]|\\\\|(?:^|[\s"'=])/|(?:\.\.[\\/])+)[^"'\r\n,]*)");
    static const QRegularExpression secrets(R"((?:password|passphrase|passwd|secret|token|license(?:[_ ]?(?:server|key))?|session[_ ]?key|credential|access[_ ]?key|api[_ ]?key)\s*[:=])",
        QRegularExpression::CaseInsensitiveOption);
    if (secrets.match(text).hasMatch()) return QStringLiteral("已隐去敏感字段");
    auto copy=text;
    if (text.contains('/') || text.contains('\\')) copy.replace(path,QStringLiteral("（本机路径）"));
    return copy;
}
QJsonArray safeNotes(const QStringList& notes)
{
    QJsonArray safe;
    for (const auto& note:notes) safe.append(safeText(note));
    return safe;
}
QJsonObject visibleFields(const QMap<QString,QString>& fields)
{
    QJsonObject values;
    static const QRegularExpression omit("PASSWORD|PASSPHRASE|LICEN[CS]E|SECRET|PASSWD|TOKEN|KEYFILE|COMMENTS|USER_LIBRARY|CREDENTIAL|AUTHENTICATION|(?:ACCESS|API|SESSION)[_ ]?KEY",
        QRegularExpression::CaseInsensitiveOption);
    for (auto it=fields.cbegin();it!=fields.cend();++it) {
        const auto key=it.key();
        const auto raw=it.value();
        if (omit.match(key).hasMatch()) values[key]=QStringLiteral("已隐去");
        else if (key.contains("FILE") || key=="FIL" || key.endsWith("_PATH"))
            values[key]=QFileInfo(QDir::fromNativeSeparators(unquote(raw))).fileName();
        else values[key]=safeText(raw);
    }
    return values;
}
QJsonValue safeValue(const QJsonValue& input,int level=0)
{
    if (level>=18) return QStringLiteral("已省略深层数据");
    if (input.isString()) return safeText(input.toString());
    if (input.isArray()) {
        QJsonArray values;
        for (const auto& v:input.toArray()) values.append(safeValue(v,level+1));
        return values;
    }
    if (!input.isObject()) return input;
    static const QRegularExpression hidden(
        "password|passphrase|licen[cs]e|passwd|secret|token|keyfile|user_library|credential|authentication|(?:access|api|session)[_ ]?key",
        QRegularExpression::CaseInsensitiveOption);
    QJsonObject values;
    const auto o=input.toObject();
    for (auto it=o.constBegin();it!=o.constEnd();++it) {
        if (it.key()=="pieces" || it.key()=="stepBase64" || it.key()=="recipe" || it.key()=="binaryData") continue;
        if (hidden.match(it.key()).hasMatch()) values[it.key()]=QStringLiteral("已隐去");
        else values[safeText(it.key())]=safeValue(it.value(),level+1);
    }
    return values;
}
QJsonObject buildIdentity()
{
    // 模块摘要和文件版本用于核对不同工位，以进程为单位计算一次。报告不写安装路径。
    static const auto data=[] {
        QJsonObject identity{{"module","MxExt_Motion"},{"qt",QString::fromLatin1(qVersion())}};
        const auto app=QCoreApplication::instance();
        if (!app) return identity;
        const auto version=QCoreApplication::applicationVersion();
        identity["version"]=version.isEmpty()?QStringLiteral("未声明"):version;
        QFile file(QDir(QCoreApplication::applicationDirPath()).filePath("MxExt_Motion.dll"));
        QCryptographicHash digest(QCryptographicHash::Sha256);
        if (file.open(QIODevice::ReadOnly) && digest.addData(&file))
            identity["moduleSha256"]=QString::fromLatin1(digest.result().toHex());
        return identity;
    }();
    return data;
}
QString recommendation(const Entry& row)
{
    const bool blocked=row.level==Level::Blocked;
    if (!blocked && row.level!=Level::Warning) return {};
    if (!row.unmapped.isEmpty()) return QStringLiteral("检查未转换的参数或选项，修正定义后重新检查");
    if (row.type=="UNITS") return QStringLiteral("核实原单位及量纲，按统一单位重新导出");
    if (row.type=="REQUEST" || row.type=="OUTPUT" || row.type=="RESULTS")
        return QStringLiteral("核对原始请求、作用端、参考系及输出时刻");
    if (row.type=="CONTACT")
        return QStringLiteral("核对接触外形、法向和摩擦参数，复算接触力与冲量");
    if (row.type.startsWith("CAB_")) return blocked?QStringLiteral("补齐绳端、绕向和材料，检查是否允许折算"):
                                                QStringLiteral("核对绕向、自由长度和各跨张力");
    if (row.type=="GRAPHICS" || row.type=="RESOURCE" || row.type=="DEPENDENCY")
        return QStringLiteral("检查资源归属及单位，按部件补齐几何或附件");
    if (row.type=="EXTERNAL" || row.type=="SCRIPT" || row.type=="INCOMPLETE")
        return QStringLiteral("在可信源环境展开依赖，另存可核对的模型定义");
    if (row.type=="INTEGRATOR" || row.type=="SIMULATE")
        return QStringLiteral("对照初态、积分精度、输出步长与终止条件");
    if (blocked) return QStringLiteral("按来源位置核对对象、引用和数值，处理后重新检查");
    return QStringLiteral("核对所列差异及受影响的测量，复算后对照结果");
}
QString handling(const Entry& row)
{
    if (row.suppressed) return QStringLiteral("源端已停用");
    if (row.level==Level::Blocked) return QStringLiteral("待处理");
    if (row.targets.isEmpty()) return QStringLiteral("仅保留记录");
    if (row.type.startsWith("CAB_")) return QStringLiteral("按确认条件折算");
    if (row.type=="REQUEST") return QStringLiteral("关联测量");
    if (row.type=="GRAPHICS") return QStringLiteral("生成或关联外形");
    return row.level==Level::Warning?QStringLiteral("部分转换"):QStringLiteral("对象或参数映射");
}
QString impactOf(const Entry& row)
{
    if (row.level==Level::Blocked) return QStringLiteral("阻止写入");
    if (row.level!=Level::Warning) return {};
    if (row.type=="REQUEST" || row.type=="OUTPUT" || row.type=="MEASURE" || row.type=="RESULTS")
        return QStringLiteral("结果对照");
    if (row.type=="GRAPHICS" || row.type=="STYLE") return QStringLiteral("显示或几何");
    return QStringLiteral("需复核");
}
QJsonArray recordIds(const QVector<int>& indices)
{
    QJsonArray result;
    for (const auto n:indices) result.append(n);
    return result;
}
QString positions(const QJsonArray& ids)
{
    QStringList list;
    for (const auto& id:ids) list << QString::number(id.toInt()+1);
    return list.join(QStringLiteral("、"));
}
QString reportCell(QString text)
{
    if (!text.isEmpty() && QString("+-=@＋－＝＠").contains(QString(text).remove(QChar(0xfeff)).trimmed().left(1))) text.prepend('\'');
    return "\""+text.replace('"',"\"\"").replace('\r',' ').replace('\n',' ')+"\"";
}
QString csvText(const QJsonValue& value)
{
    QStringList words;
    for (const auto& entry:value.toArray()) words << entry.toString();
    return words.join(QStringLiteral("、"));
}
QByteArray reportCsv(const QJsonObject& report)
{
    QByteArray text="\xef\xbb\xbf";
    const auto files=report["files"].toArray();
    auto write=[&](const QStringList& fields) {
        QStringList strings;
        for (const auto& field:fields) strings << reportCell(field);
        while (strings.size()<24) strings << QStringLiteral("\"\"");
        text+=strings.join(',').toUtf8()+"\r\n";
    };
    write({"来源","文件","起始行","结束行","对象类型","对象名称","处理状态","转换目标","依赖参数","源属性","展开值","说明","处理方式","未转换字段或选项","影响","直接引用","后续处理","目标值","源版本","模型","记录顺序","直接关联的记录","全部受影响记录","追溯状态"});
    for (const auto& issue:report["errors"].toArray())
        write({report["origin"].toString(),{},{},{},{},{},QStringLiteral("需处理"),{},{},{},{},issue.toString()});
    for (const auto& issue:report["warnings"].toArray())
        write({report["origin"].toString(),{},{},{},{},{},QStringLiteral("有差异"),{},{},{},{},issue.toString()});
    int position=0;
    for (const auto& item:report["records"].toArray()) {
        const auto row=item.toObject();
        const auto file=row["file"].toInt(-1);
        const auto label=file<0 || file>=files.size()?QString{}:files.at(file).toObject()["name"].toString();
        auto json=[](const QJsonValue& v){return QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));};
        QJsonObject targets;
        for (const auto& dest:row["target"].toArray()) {
            const auto target=dest.toString();
            if (report["targets"].toObject().contains(target)) targets[target]=report["targets"].toObject()[target];
        }
        write({report["origin"].toString(),label,QString::number(row["line"].toInt()),QString::number(row["lastLine"].toInt()),
               titleFor(row["type"].toString()),row["key"].toString(),row["status"].toString(),
               csvText(row["targetNames"]),csvText(row["parameters"]),json(row["originalFields"]),json(row["fields"]),csvText(row["notes"]),
               row["handling"].toString(),csvText(row["unmapped"]),row["impact"].toString(),csvText(row["referencedBy"]),
               row["next"].toString(),json(targets),file<0 || file>=files.size()?QString{}:files.at(file).toObject()["version"].toString(),report["model"].toString(),
               QString::number(++position),positions(row["directRows"].toArray()),
               positions(row["affectedRows"].toArray()),row["expanded"].toBool()?QStringLiteral("已按已知引用展开"):QStringLiteral("沿直接关联继续查看")});
    }
    return text;
}
} // namespace

QJsonObject Preview::report() const
{
    QJsonArray files,rows;
    QJsonObject counts,totals,objects;
    const auto meta=document.root["modelMigration"].toObject();
    auto groups=document.root["motionData"].toObject();
    for (const auto& key:{"shapes","designValues","sourceRequests"}) groups[key]=meta.value(key);
    groups["curveRequests"]=document.entity("scenarios",0)["curveRequests"];
    for (const auto& key:groups.keys()) {
        for (const auto& entry:groups[key].toArray()) {
            auto def=entry.toObject();
            const int id=def["id"].toInt(-1);
            if (id<0) continue;
            if (def.contains("name")) def["name"]=safeText(def["name"].toString());
            def.remove("curveRequests");
            def.remove("pieces");
            objects[key+"/"+QString::number(id)]=def;
        }
    }
    for (const auto& key:{"designValues","sourceRequests","ports","runtimeVariables","constantArrays","sourceEquations"}) {
        const auto array=meta.value(key).toArray();
        for (int i=0;i<array.size();++i) {
            auto row=array.at(i).toObject();
            row["name"]=safeText(row["label"].toString(row["name"].toString()));
            objects[QString(key)+"/"+QString::number(i)]=row;
        }
    }
    for (const auto& f:inputs)
        files.append(QJsonObject{{"name",safeText(f.label)},{"sha256",QString::fromLatin1(f.digest.toHex())},
                                 {"version",f.version.isEmpty()?QStringLiteral("未声明"):f.version}});
    const ImpactGraph graph(*this);
    // 批量报告按边计量反复展开的工作量。原始直连关系不设展示条数上限。
    int searchBudget=400000, deferred=0;
    int position=0,unmappedCount=0;
    QJsonArray gaps;
    for (const auto& r:records) {
        const int n=position++;
        const auto status=r.status();
        if (r.level==Level::Blocked || r.level==Level::Warning) gaps.append(n);
        unmappedCount+=r.unmapped.size();
        counts[status]=counts.value(status).toInt()+1;
        auto split=totals.value(r.type).toObject();
        split[status]=split.value(status).toInt()+1;
        totals[safeText(r.type)]=split;
        QJsonArray destinations;
        for (const auto& target:r.targets) {
            auto label=objects.value(target).toObject()["name"].toString();
            if (label.isEmpty()) label=titleFor(r.type);
            destinations << safeText(label);
        }
        QStringList directNames;
        for (const int index:graph.direct(n)) {
            const auto& item=records.at(index);
            const auto file=item.file!=r.file?inputs.value(item.file).label+QStringLiteral(" "):QString();
            directNames << QStringLiteral("%1（%2行 %3）").arg(item.title().left(180),file.left(160)).arg(item.line);
        }
        bool complete=false;
        const auto closure=graph.closure(n,searchBudget,complete);
        if (!complete) ++deferred;
        const auto unknown=r.type=="EXTERNAL" || r.type=="INCOMPLETE";
        auto origin=visibleFields(r.originalFields);
        if (r.type=="DATASET" || r.type=="OUTPUT_NAME") origin={};
        const auto key=r.type=="DATASET" || r.type=="OUTPUT_NAME"?
            QFileInfo(QDir::fromNativeSeparators(unquote(r.key))).fileName():safeText(r.key);
        rows.append(QJsonObject{{"file",r.file},{"line",r.line},{"lastLine",r.endLine},
            {"type",safeText(r.type)},{"key",key},{"sourceLabel",safeText(r.sourceLabel)},{"status",status},{"owner",safeText(r.owner)},
            {"handling",handling(r)},{"impact",impactOf(r)},{"next",recommendation(r)},
            {"unmapped",safeNotes(r.unmapped)},{"referencedBy",safeNotes(directNames)},
            {"directRows",recordIds(graph.direct(n))},{"affectedRows",complete?recordIds(closure):QJsonArray{}},
            {"expanded",complete},
            {"context",safeText(r.context)},{"variant",safeText(r.variant)},
            {"fields",unknown?QJsonObject{}:visibleFields(r.fields)},{"originalFields",unknown?QJsonObject{}:origin},
            {"options",safeNotes(r.flags)},{"target",QJsonArray::fromStringList(r.targets)},{"targetNames",destinations},
            {"parameters",safeNotes(r.dependsOn)},{"suppressed",r.suppressed},{"notes",safeNotes(r.notes)}});
    }
    const auto read=reviewOnly?QStringLiteral("受限草稿（只读）"):assisted?QStringLiteral("源程序辅助转换"):inputs.isEmpty()?QStringLiteral("未完成读取"):
        (format=="CMD" || format=="ADM" || format=="ACF")?QStringLiteral("文本直读"):QStringLiteral("仅检查");
    const auto ready=canImport();
    const QJsonObject state{{"reading",read},{"representation",!ready?QStringLiteral("有阻断项"):
        problemCount(false)>0?QStringLiteral("可编辑，存在差异"):QStringLiteral("已建立模型映射")},
        {"behavior",ready?QStringLiteral("待求解"):QStringLiteral("不能提交")},{"comparison","未复算"}};
    const QJsonObject acceptance{{"reviewed",false},{"sourceCompared",false},{"checkedRecords",records.size()},
          {"unmappedFields",unmappedCount},{"differenceRecords",gaps},{"canCommit",ready},
          {"independentRunVerified",false},{"needsSourceApplication",assisted || format=="BIN"},
          {"portableVerified",false}};
    const auto scenarios=document.collection("scenarios");
    QJsonArray jobs;
    for (const auto& v:scenarios) {
        const auto o=v.toObject();
        jobs.append(QJsonObject{{"name",safeText(o["name"].toString())},{"analysis",o["analysisType"]},
           {"endTimeS",o["endTime"]},{"outputStepS",o["stepSize"]},{"outputChanges",o["outputChanges"]},
           {"maxInternalStepS",o.contains("maxInternalStep")?o["maxInternalStep"]:o["mnfMaxInternalStep"]},{"fromSource",meta.value("hasSourceScenario")}});
    }
    return {{"version",3},{"reviewOnly",reviewOnly},{"build",buildIdentity()},{"format",format},{"model",safeText(model)},{"assisted",assisted},
            {"dependencies",QJsonObject{{"indexBase",0},{"directLinks",graph.linkCount()},{"deferred",deferred},
             {"scope",QStringLiteral("按已识别且唯一的来源引用追踪，未执行的脚本及来源不明的隐式引用需单独核对")}}},
            {"review",acceptance},{"scenarios",jobs},{"ports",safeValue(meta["ports"])},{"externalControllerConnected",false},{"origin",safeText(origin)},{"files",files},{"records",rows},{"importable",ready},
            {"status",state},{"totals",counts},{"byType",totals},{"targets",safeValue(objects)},
            {"units",meta.value("units")},{"unitConsistency",unitConsistency},{"sourceUnitChoice",sourceUnitChoice},
            {"targetUnits",QJsonObject{{"length","mm"},{"mass","kg"},
                {"time","s"},{"force","N"},{"torque","N·mm"},{"angle","°"}}},
            {"hasSourceScenario",meta.value("hasSourceScenario")},{"decision",meta.value("cableApproximation")},
            {"errors",safeNotes(errors)},{"warnings",safeNotes(warnings)},{"cableRoutes",safeValue(cableRoutes)},
            {"cableExpansion",safeValue(document.root.value("modelMigration").toObject().value("cableExpansion"))},
            {"cableOptions",QJsonObject{{"approximationApproved",meta.value("cableApproximation")},
                {"separatePulleys",meta.value("separatePulleys")},{"dampingNsPerMm",meta.value("cableDamping")}}},
            {"geometryLinks",safeValue(geometryLinks)},{"calculated",false}};
}

bool Preview::saveReport(const QString& path, QString& error) const
{
    const QFileInfo dest(path);
    for (const auto& f:inputs)
        if (QFileInfo(f.path)==dest) {
            error=QStringLiteral("请另选报告文件，不能覆盖原件");
            return false;
        }
    const auto ext=dest.suffix().toLower();
    if (ext!="json" && ext!="csv") {
        error=QStringLiteral("请选择 JSON 或 CSV 格式保存检查报告");
        return false;
    }
    QSaveFile file(path);
    const auto bytes=ext=="csv"?reportCsv(report()):QJsonDocument(report()).toJson(QJsonDocument::Indented);
    if (file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.commit()) return true;
    error=file.errorString();
    return false;
}

bool Preview::canSaveReview() const
{
    return !reviewOnly && problemCount(true)>0 && !inputs.isEmpty() &&
           !inputs.front().digest.isEmpty() && (format=="CMD" || format=="ADM" || format=="ACF");
}

namespace {
QByteArray reviewDigest(const QJsonObject& payload)
{
    return QCryptographicHash::hash(QJsonDocument(payload).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha256).toHex();
}

bool readReview(const QJsonObject& root,Preview& result)
{
    const auto data=root.value("review").toObject();
    if (root.size()!=4 || root.value("kind")!="MxMotionReview" || root.value("version")!=1 ||
        data.isEmpty() || root.value("sha256").toString().toLatin1()!=reviewDigest(data)) return false;
    const auto files=data.value("files").toArray(),rows=data.value("records").toArray();
    if (files.isEmpty() || files.size()>4096 || rows.size()>maxRecords || data.size()!=7) return false;
    auto name=[](const QString& text) {
        return !text.isEmpty() && text.size()<=512 && text!="." && text!=".." &&
               !text.contains('/') && !text.contains('\\') && !text.contains(':') && !text.contains(QChar::Null);
    };
    auto notes=[](const QJsonValue& list,QStringList& into) {
        if (!list.isArray() || list.toArray().size()>maxRecords) return false;
        for (const auto& v:list.toArray()) {
            if (!v.isString() || v.toString().size()>maxRecordBytes) return false;
            into<<safeText(v.toString());
        }
        return true;
    };
    Preview draft;
    draft.reviewOnly=true;
    draft.format="MXREVIEW";
    draft.origin=data.value("origin").toString();
    draft.model=safeText(data.value("model").toString());
    if (!name(draft.origin) || draft.model.size()>maxRecordBytes || !data.value("assisted").isBool() ||
        !notes(data.value("errors"),draft.errors) || !notes(data.value("warnings"),draft.warnings)) return false;
    draft.assisted=data.value("assisted").toBool();
    for (const auto& v:files) {
        const auto o=v.toObject();
        const auto hash=o.value("sha256").toString().toLatin1();
        const auto file=o.value("name").toString();
        if (o.size()!=2 || !name(file) || hash.size()!=64 || QByteArray::fromHex(hash).toHex()!=hash) return false;
        // 从草稿读取的名称只参与展示。禁止据此查找本机或网络文件。
        draft.inputs.append({{},QByteArray::fromHex(hash),file,{}});
    }
    if (draft.inputs.front().label!=draft.origin) return false;
    for (int n=0;n<rows.size();++n) {
        const auto o=rows.at(n).toObject();
        Entry row;
        row.file=o.value("file").toInt(-1);
        row.line=o.value("line").toInt(-1);
        row.endLine=o.value("end").toInt(-1);
        row.key=safeText(o.value("key").toString());
        row.sourceLabel=safeText(o.value("sourceLabel").toString());
        row.type=safeText(o.value("type").toString());
        const int level=o.value("level").toInt(-1);
        if ((o.size()!=8 && !(o.size()==9 && o.value("sourceLabel").isString())) || row.sourceLabel.size()>200 || row.file<0 || row.file>=files.size() || row.line<0 || row.endLine<0 ||
            row.key.size()>maxRecordBytes || row.type.size()>maxRecordBytes ||
            level<0 || level>int(Level::Blocked) || !notes(o.value("notes"),row.notes) ||
            !o.value("next").isArray()) return false;
        row.level=static_cast<Level>(level);
        QVector<int> direct;
        QSet<int> seen;
        for (const auto& item:o.value("next").toArray()) {
            const int target=item.toInt(-1);
            if (target<0 || target>=rows.size() || target==n || seen.contains(target)) return false;
            direct.append(target);seen.insert(target);
        }
        draft.records.append(row);
        draft.reviewLinks.append(direct);
    }
    if (!draft.problemCount(true)) return false;
    result=std::move(draft);
    return true;
}
Preview openReview(const QString& path)
{
    QFile file(path);
    Preview out;
    out.reviewOnly=true;
    out.format="MXREVIEW";
    out.origin=QFileInfo(path).fileName();
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)) {
        out.errors<<QStringLiteral("无法读取草稿，请检查文件位置和权限");
        return out;
    }
    const auto bytes=file.read(maxBytes+1);
    if (bytes.size()>maxBytes || file.error()!=QFile::NoError ||
        !readReview(QJsonDocument::fromJson(bytes).object(),out))
        out.errors<<QStringLiteral("草稿损坏、超过 32 MB 或版本不支持，请重新选择源文件");
    return out;
}
} // namespace

bool Preview::saveReview(const QString& path,QString& error) const
{
    error.clear();
    if (!canSaveReview()) {error=QStringLiteral("只有读到原件且还有问题需要处理时才可保存草稿");return false;}
    const QFileInfo destination(path);
    if (destination.suffix().compare("mxreview",Qt::CaseInsensitive) || destination.isSymLink()) {
        error=QStringLiteral("请选择独立的 .mxreview 草稿文件");return false;
    }
    QJsonArray files,rows;
    for (const auto& f:inputs) {
        if (destination==QFileInfo(f.path)) {error=QStringLiteral("不能覆盖源文件或附件");return false;}
        files.append(QJsonObject{{"name",QFileInfo(f.label).fileName()},{"sha256",QString::fromLatin1(f.digest.toHex())}});
    }
    const ImpactGraph graph(records);
    for (int i=0;i<records.size();++i) {
        const auto& row=records.at(i);
        const bool hidden=row.type=="EXTERNAL" || row.type=="INCOMPLETE" || row.type=="COMMENT";
        const auto key=hidden?QString():row.type=="DATASET" || row.type=="OUTPUT_NAME"?
            QFileInfo(QDir::fromNativeSeparators(unquote(row.key))).fileName():safeText(row.key);
        QJsonObject view{{"type",safeText(row.type)},{"key",key},{"file",row.file},{"line",row.line},
                         {"end",row.endLine},{"level",int(row.level)},{"notes",safeNotes(row.notes)},
                         {"next",recordIds(graph.direct(i))}};
        if (!row.sourceLabel.isEmpty()) view["sourceLabel"]=safeText(row.sourceLabel);
        rows.append(view);
    }
    const QJsonObject data{{"origin",origin},{"model",safeText(model)},{"assisted",assisted},{"files",files},
                           {"records",rows},{"errors",safeNotes(errors)},{"warnings",safeNotes(warnings)}};
    const QJsonObject root{{"kind","MxMotionReview"},{"version",1},{"review",data},
                           {"sha256",QString::fromLatin1(reviewDigest(data))}};
    const auto bytes=QJsonDocument(root).toJson(QJsonDocument::Compact);
    Preview verified;
    if (bytes.size()>maxBytes || !readReview(root,verified)) {
        error=QStringLiteral("草稿超过大小限制或记录不完整，请导出检查报告");return false;
    }
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.commit()) return true;
    error=file.errorString();return false;
}

BatchOutcome packageModels(const QStringList& sources,const QString& root,const QString& destination,bool exportModels,
                           const std::function<bool()>& canceled,
                           const std::function<bool(const MotionOcc::NativeMotionDocument&,QString&)>& geometryCheck,
                           const std::function<void(int)>& progress)
{
    BatchOutcome result;
    const auto sourceRoot=QDir(root).canonicalPath();
    if (sources.isEmpty() || root.isEmpty() || sourceRoot.isEmpty() || destination.isEmpty() ||
        !QFileInfo(destination).isDir()) {
        result.error=QStringLiteral("请选择有模型文件的工程目录和可写入的输出目录");
        return result;
    }
    QTemporaryDir output(QDir(destination).absoluteFilePath(QStringLiteral("模型迁移-XXXXXX")));
    if (!output.isValid()) {
        result.error=QStringLiteral("无法建立新的输出目录，请检查访问权限和路径长度");
        return result;
    }
    result.directory=output.path();
    output.setAutoRemove(false);
    auto save=[](const QString& path,const QByteArray& bytes) {
        QSaveFile target(path);
        return target.open(QIODevice::WriteOnly) && target.write(bytes)==bytes.size() && target.commit();
    };
    QJsonArray entries;
    QByteArray sheet="\xef\xbb\xbf";
    auto line=[&](const QStringList& values) {
        QStringList cells;
        for (const auto& cell:values) cells << reportCell(cell);
        sheet+=cells.join(',').toUtf8()+"\r\n";
    };
    line({"相对路径","格式","模型","处理结果","阻断项","差异项","输出目录","工程","说明","草稿"});
    int ready=0,issues=0,failed=0,warningFiles=0;
    bool stopped=false;
    const QDir sourceDir(sourceRoot);
    for (int i=0;i<sources.size();++i) {
        if (canceled && canceled()) {stopped=true;break;}
        const QFileInfo source(sources[i]);
        const auto canonical=source.canonicalFilePath();
        const bool allowed=source.isFile() && !source.isSymLink() && inside(sourceRoot,canonical);
        const auto key=allowed?sourceDir.relativeFilePath(canonical):source.fileName();
        const auto format=source.suffix().toUpper();
        const auto folder=QString("%1_").arg(i+1,4,10,QChar('0'))+source.completeBaseName().left(42)
            .replace(QRegularExpression("[^\\p{L}\\p{N}_-]"),"_");
        const auto prefix=folder+"/";
        auto path=[&](const QString& name){return output.filePath(prefix+name);};
        QString error,message,status,filename,model,draft;
        bool transferred=false,reports=false;
        int warnings=0,blocked=0;
        try {
            Options options;
            options.resourceRoot=sourceRoot;
            Preview preview;
            if (allowed) preview=inspect(canonical,options);
            else {
                preview.format=format;
                preview.origin=source.fileName();
                preview.errors<<QStringLiteral("源文件已丢失或超出工程目录");
            }
            if (canceled && canceled()) {stopped=true;break;}
            model=safeText(preview.model);
            const auto details=preview.report();
            blocked=preview.problemCount(true);
            warnings=preview.problemCount(false);
            reports=QDir(output.path()).mkdir(folder) &&
                save(path("report.json"),QJsonDocument(details).toJson()) &&
                save(path("report.csv"),reportCsv(details));
            if (!reports) error=QStringLiteral("无法完整写入检查报告");
            else if (!preview.canImport()) {
                message=details.value("errors").toArray().at(0).toString();
                for (const auto& e:preview.records) {
                    if (!message.isEmpty()) break;
                    if (e.type=="CAB_ROUTE" && e.level==Level::Blocked && !e.notes.isEmpty())
                        message=safeText(e.notes.back());
                }
                for (const auto& e:preview.records) {
                    if (!message.isEmpty()) break;
                    if (e.level==Level::Blocked) message=safeText(e.notes.value(0));
                }
                if (message.isEmpty()) message=QStringLiteral("请按逐项报告补齐条件，单独重新检查");
                if (exportModels && preview.canSaveReview()) {
                    QString reason;
                    if (preview.saveReview(path("review.mxreview"),reason)) draft="review.mxreview";
                    else message+=QStringLiteral("。草稿未保存，")+safeText(reason);
                }
            } else if (!exportModels) transferred=true;
            else if (!preview.unchanged(error)) {
                if (error.isEmpty()) error=QStringLiteral("预检后来源已更改");
            } else {
                // 写入同目录暂存文件，重读并检查后才公开可导入的后缀。
                const QString temp=path("saving.tmp");
                const QString target=folder.mid(folder.indexOf('_')+1).isEmpty()?QStringLiteral("模型.motion.json"):
                    folder+QStringLiteral(".motion.json");
                MotionOcc::NativeMotionDocument verified;
                if (!MotionOcc::writeNativeMotionDocument(temp,preview.document,error,true) ||
                    !MotionOcc::readNativeMotionDocument(temp,verified,error) ||
                    verified.root!=preview.document.root ||
                    (geometryCheck && !geometryCheck(verified,error))) {
                    if (error.isEmpty()) error=QStringLiteral("保存后核对未通过，未生成可打开的工程");
                } else if (canceled && canceled()) {
                    stopped=true;
                    message=QStringLiteral("本项已取消");
                } else if (!preview.unchanged(error) || !QFile::rename(temp,path(target))) {
                    if (error.isEmpty()) error=QStringLiteral("保存失败，请检查可用空间和路径长度");
                } else {
                    filename=target;
                    transferred=true;
                }
                if (!transferred && QFileInfo::exists(temp)) QFile::remove(temp);
            }
        } catch (...) {
            error=QStringLiteral("此文件处理异常，请核对结构和可用内存");
        }
        if (transferred) {
            ++ready;
            if (warnings>0) ++warningFiles;
            status=exportModels?QStringLiteral("已导出"):QStringLiteral("可导入");
            if (warnings>0) status+=QStringLiteral("，有差异");
        } else if (!error.isEmpty()) {
            ++failed;
            status=QStringLiteral("处理失败");
            message=safeText(error);
        } else {
            ++issues;
            status=stopped?QStringLiteral("已取消"):QStringLiteral("需处理");
        }
        const auto itemDir=reports?folder:QString();
        line({key,format,model,status,QString::number(blocked),QString::number(warnings),itemDir,filename,message,draft});
        entries.append(QJsonObject{{"source",key},{"format",format},{"model",model},{"status",status},{"ready",transferred},
            {"blocked",blocked},{"warnings",warnings},{"directory",itemDir},{"project",filename},{"draft",draft},{"note",message}});
        if (progress) progress(entries.size());
        if (stopped) break;
    }
    const auto state=stopped?QStringLiteral("已取消"):ready==sources.size()?QStringLiteral("全部完成"):
                     ready?QStringLiteral("部分完成"):QStringLiteral("全部未完成");
    result.summary={{"version",1},{"status",state},{"canceled",stopped},{"total",sources.size()},
        {"exportModels",exportModels},{"processed",entries.size()},{"ready",ready},{"withDifferences",warningFiles},
        {"blocked",issues},{"failed",failed},{"calculated",false},{"sourceCompared",false},{"entries",entries}};
    if (!save(output.filePath("summary.json"),QJsonDocument(result.summary).toJson()) ||
        !save(output.filePath("summary.csv"),sheet))
        result.error=QStringLiteral("未能完整保存汇总，请核对已写入的各模型目录和剩余磁盘空间");
    return result;
}

QStringList candidateInputs(const QString& directory)
{
    QStringList inputs;
    if (!QFileInfo(directory).isDir()) return inputs;
    QDirIterator it(directory, {"*.adm","*.cmd","*.acf","*.bin"}, QDir::Files|QDir::NoSymLinks,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) inputs << it.next();
    inputs.sort(Qt::CaseInsensitive);
    return inputs;
}

bool readText(const QString& name, Preview& out, QStringList& lines)
{
    QFile f(name);
    if (!QFileInfo(f).isFile() || !f.open(QIODevice::ReadOnly)) {
        out.errors << QStringLiteral("无法读取 %1，请核对文件位置和权限").arg(QFileInfo(f).fileName());
        return false;
    }
    const auto raw=f.read(maxBytes+1);
    if (raw.isEmpty() || raw.size()>maxBytes || f.error()!=QFile::NoError) {
        out.errors << QStringLiteral("文件为空、读取失败或超过单份文本 32 MB 的检查上限");
        return false;
    }
    out.inputs.append({QFileInfo(f).absoluteFilePath(),QCryptographicHash::hash(raw,QCryptographicHash::Sha256),
                       QFileInfo(f).fileName()});
    auto* codec=QTextCodec::codecForUtfText(raw,QTextCodec::codecForName("UTF-8"));
    auto text=codec->toUnicode(raw);
    if (text.contains(QChar::ReplacementCharacter) && !raw.contains('\0')) {
        if (auto* legacy=QTextCodec::codecForName("GB18030")) {
            text=legacy->toUnicode(raw);
            out.warnings << QStringLiteral("非标准文本按中文编码读取，请核对对象名");
        }
    }
    if (text.contains(QChar::ReplacementCharacter) || text.contains(QChar::Null)) {
        out.errors << QStringLiteral("文件包含二进制数据或未知编码，无法按文本处理");
        return false;
    }
    text.replace("\r\n","\n").replace('\r','\n');
    if (text.count('\n')>500000) {
        out.errors << QStringLiteral("文本行数超过检查上限，请按模型分别导出");
        return false;
    }
    if (name.endsWith(".cmd",Qt::CaseInsensitive)) {
        static const QRegularExpression version(R"((?:^|\n)[!\s]*CMD\s+Version\s*:\s*(\d+(?:\.\d+)*))",
            QRegularExpression::CaseInsensitiveOption);
        const auto found=version.match(text.left(2048));
        if (found.hasMatch()) out.inputs.last().version="CMD "+found.captured(1);
    }
    lines=text.split('\n');
    return true;
}

Preview inspect(const QString& fileName, const Options& options)
{
    Preview out;
    const auto info=QFileInfo(fileName);
    out.format=info.suffix().toUpper();
    if (out.format=="MXREVIEW") return openReview(fileName);
    out.origin=info.fileName();
    out.assisted=options.assisted;
    if (out.assisted) {
        if (options.databaseSource.isEmpty() || options.databaseDigest.isEmpty()) {
            out.errors << QStringLiteral("缺少原始数据库记录");
            return out;
        }
        out.origin=QFileInfo(options.databaseSource).fileName();
        out.inputs.append({options.databaseSource,options.databaseDigest,out.origin,options.sourceVersion});
        out.warnings << QStringLiteral("经本机源程序导出后读取，请核对导出范围和附件");
    }
    if (out.format=="BIN") {
        out.errors << QStringLiteral("此数据库需要本机源程序辅助转换。也可选取已导出的建模命令或求解文件");
        return out;
    }
    if (out.format!="CMD" && out.format!="ADM" && out.format!="ACF") {
        out.errors << QStringLiteral("请选择建模命令、求解数据、分析命令或数据库文件");
        return out;
    }
    QStringList lines;
    if (!readText(fileName,out,lines)) return out;
    const int index=out.inputs.size()-1;
    if (out.format=="CMD") parseCommands(out,index,lines,options);
    else if (out.format=="ADM") parseDataset(out,index,lines);
    else {
        parseDataset(out,index,lines,true);
        if (out.records.isEmpty() || out.records.front().type!="DATASET") {
            out.errors << QStringLiteral("缺少分析所用的求解模型文件名");
            return out;
        }
        auto& ref=out.records.front();
        QString dataset=options.analysis;
        QString name=unquote(ref.key),reason;
        if (!name.endsWith(".adm",Qt::CaseInsensitive)) name+=".adm";
        if (dataset.isEmpty() && !safeReference(fileName,options.resourceRoot,name,dataset,reason)) {
            ref.issue(reason);
            return out;
        }
        if (!dataset.endsWith(".adm",Qt::CaseInsensitive)) {
            ref.issue(QStringLiteral("分析文件只能关联求解数据集"));
            return out;
        }
        ref.notes << QFileInfo(dataset).fileName();
        if (!options.analysis.isEmpty())
            ref.issue(QStringLiteral("已指定替代的求解文件，请核对模型来源"),false);
        if (!readText(dataset,out,lines)) return out;
        parseDataset(out,out.inputs.size()-1,lines);
    }
    if (!options.analysis.isEmpty() && out.format!="ACF") {
        if (!options.analysis.endsWith(".acf",Qt::CaseInsensitive) ||
            !readText(options.analysis,out,lines)) {
            out.errors << QStringLiteral("附加工况需选择分析命令文件");
            return out;
        }
        const auto first=out.records.size();
        parseDataset(out,out.inputs.size()-1,lines,true);
        if (out.records.size()>first) {
            auto& ref=out.records[first];
            const QString stem=QFileInfo(unquote(ref.key)).completeBaseName();
            if (stem.compare(info.completeBaseName(),Qt::CaseInsensitive)!=0)
                ref.issue(QStringLiteral("所选工况引用其他模型，请确认配对关系"));
        }
    }
    if (out.records.isEmpty()) out.errors << QStringLiteral("没有可识别的模型内容");
    if (!out.errors.isEmpty()) return out;
    mapDocument(out,options);
    if (!out.problemCount(true)) {
        QStringList issues;
        if (!MotionOcc::validateNativeMotionDocument(out.document,issues))
            out.errors << issues;
    }
    if (out.problemCount(true)) out.document={};
    return out;
}
} // namespace MxMotionExt::Migration
