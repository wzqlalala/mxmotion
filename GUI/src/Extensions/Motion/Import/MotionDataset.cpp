#include "MotionMigration_p.h"

namespace MxMotionExt::Migration {
namespace {

// 只读取紧邻声明的单行名称注释。名称仅供显示，所有引用、求值和依赖关系仍使用原键。
QString sourceLabel(const QString& comment,const QString& type)
{
    static const QRegularExpression label(
        R"(^\s*!\s*adams_view_name\s*=\s*'([\p{L}_][\p{L}\p{N}_. \-]{0,159})'\s*$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto hit=label.match(comment);
    if (!hit.hasMatch()) return {};
    const auto text=hit.captured(1).trimmed();
    static const QRegularExpression segment(
        R"(^(.+)\._(Ele|Ein|Egf|Evf|Ece|Bea|Inl|For|Bac)_(\d+)(?:_(\d+))?_?$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto element=segment.match(text);
    if (!element.hasMatch()) return text;
    const auto kind=element.captured(2).toUpper();
    const QString caption=kind=="ELE" && type=="PART"?"绳段":kind=="EIN" && type=="JPRIM"?"绳段导向":
        kind=="EGF" && type=="GFORCE"?"段间力":kind=="EVF" && type=="VFORCE"?"轮槽接触力":"";
    if (caption.isEmpty()) return text;
    auto number=element.captured(3);
    if (!element.captured(4).isEmpty()) number+=" · "+element.captured(4);
    return element.captured(1)+" · "+caption+" "+number;
}

QString longKeyword(const QString& word)
{
    static const QMap<QString,QString> aliases{
        {"PA","PART"},{"MA","MARKER"},{"MAR","MARKER"},{"JOI","JOINT"},{"JO","JOINT"},{"JPR","JPRIM"},{"JPRI","JPRIM"},
        {"ACC","ACCGRAV"},{"GRA","GRAPHICS"},{"UNI","UNITS"},{"REQ","REQUEST"},
        {"OUT","OUTPUT"},{"SIM","SIMULATE"},{"INT","INTEGRATOR"},{"MOT","MOTION"},
        {"SPR","SPRINGDAMPER"},{"SFO","SFORCE"},{"VAR","VARIABLE"},{"BUS","BUSHING"}};
    return aliases.value(word,word);
}

void decodeRow(Entry& row, bool analysis)
{
    const int slash=row.text.indexOf('/');
    const QString word=(slash<0?row.text:row.text.left(slash)).trimmed().toUpper();
    row.type=longKeyword(word);
    if (slash<0) {
        if (word!="END" && word!="STOP") row.issue(QStringLiteral("未识别的语句，请核对文件和版本"));
        return;
    }
    QString tail=row.text.mid(slash+1).trimmed();
    // REQUEST 的 C= 是自由说明，可能含逗号、等号及带括号的列名。
    if (row.type=="REQUEST") {
        static const QRegularExpression comment("(?:,|\\\\)\\s*C\\s*=\\s*([^\\r\\n]*)", QRegularExpression::CaseInsensitiveOption);
        const auto m=comment.match(tail);
        if (m.hasMatch()) {
            putField(row,"C",m.captured(1));
            // 自由说明只占当前物理行。后续行仍可能是 F2…F8 的结果表达式。
            tail.remove(m.capturedStart(),m.capturedLength());
        }
    }
    tail.remove('\n');
    static const QRegularExpression id("^([0-9]+)\\s*(?:[,\\\\]|$)");
    const auto match=id.match(tail);
    if (match.hasMatch()) {
        row.key=normalized(match.captured(1));
        tail=tail.mid(match.capturedEnd());
    }
    static const QRegularExpression field("^([a-zA-Z_][a-zA-Z_0-9]*)\\s*=\\s*(.*)$");
    static const QRegularExpression token("^[a-zA-Z_][a-zA-Z_0-9]*$");
    const auto parts=splitList(tail,",\\");
    QString last;
    QStringList values;
    int layer=0;
    // 求解数据会把分量函数写为单独的续行，字段名后常留空。数组等列表仍保留原来的逗号。
    auto component=[&] {
        return (row.type=="GFORCE" || row.type=="VFORCE" || row.type=="VTORQUE") &&
            (last=="FX" || last=="FY" || last=="FZ" || last=="TX" || last=="TY" || last=="TZ");
    };
    auto flush=[&] {
        if (last.isEmpty()) return;
        QString value=values.join(last=="FUNCTION" || component()?" ":",");
        // 多层曲线每行 Y 的首项为层值，按文件中的先后次序保留。
        if (row.type=="SPLINE" && last=="Y" && ++layer>1) last+="_"+QString::number(layer);
        putField(row,last,value);
        values.clear();
        last.clear();
    };
    for (const QString& part:parts) {
        if (part.isEmpty()) continue;
        const auto p=field.match(part);
        if (p.hasMatch()) {
            flush();
            last=p.captured(1).toUpper();
            if (last=="MA" && row.type=="PART") last="MASS";
            values << p.captured(2);
        } else if (!last.isEmpty() && (last=="FUNCTION" || component() || !token.match(part).hasMatch())) {
            values << part;
        } else {
            flush();
            row.flags << part.toUpper();
        }
    }
    flush();
    if (analysis && row.type!="SIMULATE" && row.type!="STOP" && row.type!="INTEGRATOR"
        && row.type!="OUTPUT" && row.type!="RESULTS")
        row.issue(QStringLiteral("分析脚本中的操作尚未还原，需检查状态变化"));
}

QString noComment(const QString& text)
{
    QChar quoted;
    for (int i=0;i<text.size();++i) {
        if (text[i]=='"' || text[i]=='\'') {
            if (quoted.isNull()) quoted=text[i];
            else if (quoted==text[i]) quoted=QChar();
        } else if (quoted.isNull() && text[i]=='!') return text.left(i).trimmed();
    }
    return text.trimmed();
}
} // namespace

void parseDataset(Preview& out, int file, const QStringList& lines, bool analysis)
{
    Entry row;
    int count=0;
    QString previousPart,previousKind;
    bool end=false, hasModel=false;
    const auto finish=[&] {
        if (row.text.isEmpty()) return;
        static const QRegularExpression title("^(?:ADAMS[ /]VIEW\\s+)?MODEL\\s+NAME\\s*:\\s*(.+)$",
                                            QRegularExpression::CaseInsensitiveOption);
        const auto m=title.match(row.text);
        if (analysis && !count) {
            row.type="DATASET";
            row.key=row.text;
            static const QRegularExpression ref("^FILE\\s*/\\s*MODEL\\s*=\\s*([^,]+)$",
                                              QRegularExpression::CaseInsensitiveOption);
            const auto refMatch=ref.match(row.key);
            if (refMatch.hasMatch()) row.key=refMatch.captured(1).trimmed();
        } else if (analysis && count==1 && !row.text.contains('/') &&
                   row.text.compare("STOP",Qt::CaseInsensitive)!=0) {
            row.type="OUTPUT_NAME";
            row.key=row.text;
            row.notes << QStringLiteral("仅保留源端的结果名");
        } else if (!analysis && !count && (m.hasMatch() ||
                    (!row.text.contains('/') && row.text.compare("END",Qt::CaseInsensitive)!=0))) {
            row.type="TITLE";
            out.model=row.key=m.hasMatch()?m.captured(1).trimmed():row.text;
        } else {
            decodeRow(row,analysis);
            if (!analysis && row.line>=2 && !row.key.isEmpty()) {
                const auto& line=lines.at(row.line-2);
                if (line.size()<=300) row.sourceLabel=sourceLabel(line,row.type);
            }
            row.originalFields=row.fields;
            if (end) row.issue(QStringLiteral("结束标志后仍有语句，请检查是否拼接了多个模型"));
            if ((row.type=="PART" || row.type=="FLEX_BODY") && !analysis) {
                previousPart=row.key;
                previousKind=row.type;
                hasModel=true;
            }
            if (row.type=="MARKER" && !analysis && !row.fields.contains("PART") &&
                !row.fields.contains("FLEX_BODY") && !previousPart.isEmpty()) {
                row.fields[previousKind]=previousPart;
                row.notes << QStringLiteral("按声明顺序继承上一部件");
            }
            if (row.type==(analysis?"STOP":"END")) end=true;
        }
        out.records.append(row);
        ++count;
        row=Entry{};
    };
    for (int n=0;n<lines.size();++n) {
        const QString text=noComment(lines[n]);
        if (text.isEmpty()) continue;
        if (row.text.isEmpty() || !(text.startsWith(',') || text.startsWith('\\') ||
                                    row.text.endsWith(',') || row.text.endsWith('\\'))) {
            finish();
            row.file=file;
            row.line=n+1;
        }
        if (out.records.size()>=maxRecords || row.text.size()+text.size()>maxRecordBytes) {
            out.errors << QStringLiteral("声明过多或单条记录过长，请分模型导出");
            return;
        }
        if (row.text.startsWith("REQ",Qt::CaseInsensitive)) row.text+='\n';
        row.text+=text;
        row.endLine=n+1;
    }
    finish();
    if (!analysis && !hasModel) out.errors << QStringLiteral("没有找到部件定义，请核对求解数据文件");
    if (!analysis && !end) out.errors << QStringLiteral("找不到文件结束标记，数据可能不完整");
    if (!analysis && out.model.isEmpty()) out.model=QFileInfo(out.inputs[file].label).completeBaseName();
    if (analysis && !end) out.warnings << QStringLiteral("未发现分析结束标志，请核对工况是否完整");
}
} // namespace MxMotionExt::Migration
