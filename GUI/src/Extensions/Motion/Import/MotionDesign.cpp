#include "MotionMapping_p.h"
#include <QLocale>
#include <QJsonDocument>
#include <algorithm>

namespace MxMotionExt::Migration {
namespace {
using Document=MotionOcc::NativeMotionDocument;
using ValueMap=QMap<QString,double>;

QString literal(double value) {return QString::number(value,'g',QLocale::FloatingPointShortest);}

bool yesOrNo(Entry& row,const QString& key,bool fallback=false)
{
    if (!row.fields.contains(key)) return fallback;
    const auto value=field(row,key).toUpper();
    if (logical(value)) return true;
    if (!QStringList{"NO","FALSE","OFF","0"}.contains(value))
        row.issue(QStringLiteral("请确认是否启用 %1").arg(key));
    return false;
}

QJsonArray limits(Entry& row, const QString& key,bool enabled,bool integer=false)
{
    QJsonArray result;
    if (!enabled) return result;
    const auto items=splitList(field(row,key));
    for (const auto& item:items) {
        double val=0.;
        if (!number(item,val) || (integer && val!=std::floor(val))) {
            row.issue(QStringLiteral("设计参数的范围或可选值无效"));
            return {};
        }
        result.append(val);
    }
    return result;
}

bool allowed(const QJsonArray& values,double value)
{
    for (const auto& item:values) if (item.toDouble()==value) return true;
    return false;
}

// 在源单位中计算只含数值和设计变量的表达式。引号、文件名和对象名不能当成数值执行。
class Parameters {
    QString model;
    QMap<QString,Entry*> definitions;
    QMap<QString,int> state;
    ValueMap& values;
    ValueMap overrides;
    QJsonArray& evaluated;
    QSet<QString> applied;
    int stack=0;
public:
    Parameters(QString context,const QVector<Entry*>& rows, ValueMap& v, const ValueMap& changed, QJsonArray& records):
        model(normalized(context)),values(v),evaluated(records)
    {
        for (auto* item:rows) if (item->type=="DESIGN") {
            const auto name=normalized(item->key);
            if (name.isEmpty() || definitions.contains(name))
                item->issue(QStringLiteral("设计参数未命名或同名，无法确定依赖"));
            else definitions[name]=item;
        }
        for (auto it=changed.cbegin();it!=changed.cend();++it) overrides[nameOf(it.key())]=it.value();
    }
    bool empty() const {return definitions.isEmpty();}
    QString nameOf(const QString& ref) const
    {
        auto name=normalized(ref);
        if (definitions.contains(name)) return name;
        if (name.endsWith(".real_value")) name.chop(11);
        if (name.endsWith(".integer_value")) name.chop(14);
        if (!name.startsWith('.')) name=model+"."+name;
        else if (name.count('.')==1) name=model+name;
        return name;
    }

    QString expand(Entry& row,const QString& source)
    {
        static const QRegularExpression identifier(
            QStringLiteral(R"((?<![.\w])(?:eval\s*\(\s*)?(\.?[\p{L}_][\w]*(?:\.[\p{L}_][\w]*)*)(?:\s*\))?)"),
            QRegularExpression::UseUnicodePropertiesOption|QRegularExpression::CaseInsensitiveOption);
        QString text;
        int start=0, n=0;
        auto it=identifier.globalMatch(source);
        while (it.hasNext()) {
            const auto match=it.next();
            const auto raw=match.captured(1);
            const auto id=nameOf(raw);
            if (!definitions.contains(id)) continue;
            if (++n>2048 || text.size()>maxRecordBytes) {
                row.issue(QStringLiteral("单项参数引用过多，请缩短表达式"));
                return {};
            }
            const bool eval=match.capturedStart(0)!=match.capturedStart(1);
            if (eval && !match.captured(0).endsWith(')')) {
                row.issue(QStringLiteral("仅支持直接引用设计参数的求值语句"));
                return {};
            }
            const auto dep=definitions.value(id)->key;
            if (!row.dependsOn.contains(dep)) row.dependsOn << dep;
            if (!visit(id)) {
                row.issue(QStringLiteral("参数 %1 的依赖未解析").arg(shortName(dep)));
                return {};
            }
            text+=source.mid(start,match.capturedStart()-start);
            start=eval?match.capturedEnd():match.capturedEnd(1);
            text+="("+literal(values.value(id))+")";
        }
        return start?text+source.mid(start):source;
    }

    bool visit(const QString& name)
    {
        auto& e=*definitions[name];
        if (state.value(name)==2) return values.contains(name);
        if (state.value(name)==1 || stack>=64) {
            e.issue(QStringLiteral("设计参数存在循环引用或依赖层级过深"));
            return false;
        }
        state[name]=1;
        ++stack;
        checkFields(e,"VARIABLE_NAME REAL_VALUE INTEGER_VALUE REAL UNITS COMMENTS ADAMS_ID RANGE "
                      "ALLOWED_VALUES USE_RANGE USE_ALLOWED_VALUES INDEX DELTA_TYPE");
        const bool integer=e.fields.contains("INTEGER_VALUE");
        if (int(integer)+e.fields.contains("REAL_VALUE")+e.fields.contains("REAL")!=1)
            e.issue(QStringLiteral("仅支持具有单个实数或整数值的设计参数"));
        const auto original=field(e,"REAL_VALUE INTEGER_VALUE REAL");
        const auto substituted=expand(e,original);
        QString formula;
        double value=0;
        const bool success=number(substituted,value) || compileFormula(substituted,1.,1.,formula,&value);
        if (!success || !std::isfinite(value)) e.issue(QStringLiteral("参数含未定义引用、无效运算或非数值表达式"));
        const bool derived=!e.dependsOn.isEmpty();
        auto range=limits(e,"RANGE",yesOrNo(e,"USE_RANGE",e.fields.contains("RANGE")),integer);
        const auto choices=limits(e,"ALLOWED_VALUES",yesOrNo(e,"USE_ALLOWED_VALUES",e.fields.contains("ALLOWED_VALUES")),integer);
        if (!range.isEmpty() && (range.size()!=2 || range[0].toDouble()>range[1].toDouble()))
            e.issue(QStringLiteral("参数上下限无效"));
        if (field(e,"DELTA_TYPE","ABSOLUTE").toUpper()!="ABSOLUTE")
            e.issue(QStringLiteral("相对或百分比参数区间需先确认绝对边界"));
        const double initial=value;
        if (overrides.contains(name)) {
            applied.insert(name);
            if (derived) e.issue(QStringLiteral("该参数由公式计算，请修改上游参数"));
            else value=overrides.value(name);
        }
        if (!std::isfinite(value) || (integer && (value!=std::round(value) || std::abs(value)>9007199254740991.)))
            e.issue(QStringLiteral("参数值不是有效的有限数或整数"));
        if (range.size()==2 && (value<range[0].toDouble() || value>range[1].toDouble()))
            e.issue(QStringLiteral("超出参数范围 %1 至 %2").arg(literal(range[0].toDouble()),literal(range[1].toDouble())));
        if (!choices.isEmpty() && !allowed(choices,value))
            e.issue(QStringLiteral("请在可选值中选择参数值"));
        if (e.level!=Level::Blocked) {
            values[name]=value;
            e.bind("designValues",evaluated.size());
            evaluated.append(QJsonObject{{"name",e.key},{"value",value},{"unit",field(e,"UNITS")},
                {"initial",initial},{"expression",original},{"derived",derived},{"integer",integer},
                {"dependsOn",QJsonArray::fromStringList(e.dependsOn)},{"range",range},{"choices",choices}});
        }
        --stack;
        state[name]=2;
        return values.contains(name);
    }

    void evaluate(Preview& out)
    {
        for (const auto& name:definitions.keys()) visit(name);
        for (const auto& name:overrides.keys())
            if (!applied.contains(name)) out.errors << QStringLiteral("找不到待修改的参数 %1").arg(shortName(name));
    }

    void substitute(Entry& e)
    {
        if (e.type=="DESIGN" || e.type=="STYLE" || e.type=="UPDATE") return;
        static const QSet<QString> skip{"NAME","ADAMS_ID","UNITS","COMMENTS","COMMENT","MODEL","MATERIAL_TYPE",
            "CENTER_OF_MASS_MARKER","I_MARKER","J_MARKER","INERTIA_MARKER","RELATIVE_TO","DEFAULT_COORDINATE_SYSTEM"};
        for (auto it=e.fields.begin();it!=e.fields.end();++it) {
            if (it.key().endsWith("_NAME") || skip.contains(it.key())) continue;
            const auto source=unquote(it.value());
            auto replaced=expand(e,source);
            if (source==replaced) continue;
            if (it.key().startsWith("FUNCTION") || it.key().endsWith("_FUNCTION")) {
                it.value()=replaced;
                continue;
            }
            auto before=splitList(source);
            auto parts=splitList(replaced);
            if (before.size()!=parts.size()) {
                e.issue(QStringLiteral("参数展开后分量数改变，请检查表达式"));continue;
            }
            for (int k=0;k<parts.size();++k) {
                if (before[k]==parts[k]) continue;
                double val=0;
                QString formula;
                if (!compileFormula(parts[k],1.,1.,formula,&val) || !std::isfinite(val)) {
                    e.issue(QStringLiteral("属性 %1 的参数表达式无法转换").arg(it.key()));
                    continue;
                }
                parts[k]=literal(val);
            }
            it.value()=parts.join(',');
        }
    }
};

QJsonObject storeRow(const Entry& e)
{
    QJsonObject fields;
    for (auto it=e.fields.cbegin();it!=e.fields.cend();++it) {
        if (it.key()=="COMMENTS" || it.key()=="COMMENT") continue;
        if (e.type=="SOURCE_COMMANDS") fields[it.key()]=e.key;
        else fields[it.key()]=it.value();
    }
    return {{"file",e.file},{"line",e.line},{"last",e.endLine},{"kind",e.type},{"id",e.key},
        {"context",e.context},{"variant",e.variant},{"owner",e.owner},{"fields",fields},
        {"options",QJsonArray::fromStringList(e.flags)}};
}

bool restoreRow(const QJsonObject& data,Entry& row)
{
    row.file=data.value("file").toInt(-1);
    row.line=data.value("line").toInt();
    row.endLine=data.value("last").toInt();
    row.key=data.value("id").toString();row.type=data.value("kind").toString();
    row.context=data.value("context").toString();row.variant=data.value("variant").toString();
    row.owner=data.value("owner").toString();
    const auto fields=data.value("fields").toObject();
    for (auto it=fields.begin();it!=fields.end();++it) {
        if (!it.value().isString() || it.value().toString().size()>maxRecordBytes) return false;
        row.fields[it.key()]=it.value().toString();
    }
    row.originalFields=row.fields;
    for (auto it:data.value("options").toArray()) row.flags << it.toString();
    return row.file>=0 && row.line>0 && row.endLine>=row.line && !row.type.isEmpty() && row.type!="EXTERNAL";
}
} // namespace

void Mapper::resolveDesign()
{
    auto design=options.designOverrides;
    for (const auto& key:design.keys()) if (key.startsWith("@input/")) design.remove(key);
    Parameters calculator(modelName,rows,parameters,design,parametersUsed);
    const bool hasInputs=std::any_of(rows.cbegin(),rows.cend(),[](const Entry* e){return e->type=="PINPUT";});
    if (calculator.empty() && options.designOverrides.isEmpty() && !hasInputs) return;
    // 只保留解析后的建模声明。不保存程序、命令行、显示动作和注释。
    for (auto* row:rows) {
        if ((row->type=="STYLE" && !row->fields.contains("GEOMETRY_NAME")) || row->type=="UPDATE" || row->type=="EXTERNAL" || row->type=="SCRIPT" ||
            row->type=="COMMENT" || row->type=="SOURCE_COMMANDS" || row->type=="OUTPUT_NAME") continue;
        out.recipe.append(storeRow(*row));
    }
    calculator.evaluate(out);
    for (auto* row:rows) calculator.substitute(*row);
}

Preview recalculateDesign(const Document& current,const ValueMap& changes)
{
    Preview out;
    out.designEdit=true;
    const auto data=current.root.value("modelMigration").toObject();
    const auto recipe=data.value("recipe").toArray();
    out.origin=data.value("origin").toString();
    out.format=data.value("format").toString();
    out.model=data.value("model").toString();
    if (out.format=="CMD") out.model=modelPath(out.model,{});
    out.assisted=data.value("assisted").toBool();
    if (data.value("version").toInt()!=2 || recipe.isEmpty() || !QStringList{"CMD","ADM","ACF"}.contains(out.format) ||
        recipe.size()>maxRecords || QJsonDocument(recipe).toJson(QJsonDocument::Compact).size()>maxBytes) {
        out.errors << QStringLiteral("该模型没有可重算的设计参数或参数数据版本不兼容");
        return out;
    }
    for (const auto& item:data.value("files").toArray()) {
        const auto file=item.toObject();
        out.inputs.append({{},QByteArray::fromHex(file["digest"].toString().toLatin1()),file["name"].toString(),file["version"].toString()});
    }
    for (const auto& item:recipe) {
        Entry row;
        if (!restoreRow(item.toObject(),row) || row.file>=out.inputs.size()) {
            out.errors << QStringLiteral("参数定义缺失或格式有误");
            return out;
        }
        out.records << row;
    }
    Options opt;
    opt.sourceUnitChoice=data.value("sourceUnitChoice").toString();
    for (const auto& shape:data.value("shapes").toArray()) {
        const auto object=shape.toObject();
        if (object["kind"]=="STEP") opt.storedSolids[object["binding"].toString()]=object["pieces"];
    }
    opt.allowCableApproximation=data["cableApproximation"].toBool();
    opt.equivalentCableDamping=data["cableDamping"].toDouble();
    opt.restorePulleyBodies=data["separatePulleys"].toBool();
    for (const auto& item:data.value("designValues").toArray()) {
        const auto p=item.toObject();
        if (!p["derived"].toBool()) opt.designOverrides[normalized(p["name"].toString())]=p["value"].toDouble();
    }
    for (auto it=changes.cbegin();it!=changes.cend();++it) opt.designOverrides[normalized(it.key())]=it.value();
    indexCableRoutes(out);
    mapDocument(out,opt);
    if (!out.problemCount(true)) {
        QStringList issues;
        if (!MotionOcc::validateNativeMotionDocument(out.document,issues)) out.errors << issues;
    }
    if (out.problemCount(true)) out.document={};
    return out;
}

} // namespace MxMotionExt::Migration
