#include "MotionDependencies.h"
#include "MotionMigration_p.h"
#include <QHash>
#include <QSet>
#include <algorithm>
#include <limits>

namespace MxMotionExt::Migration {
namespace {
QString column(const Entry& row,const QString& key,const QString& alternate={})
{
    return unquote(row.fields.value(key,row.fields.value(alternate)));
}
QString lineSystem(const Entry& row)
{
    return shortName(normalized(column(row,"SYS","SYSTEM")));
}
QString identity(const QString& type,const QString& key,const Entry& context)
{
    const auto name=normalized(key);
    if (name.isEmpty()) return {};
    const QChar sep(0x1f);
    const auto scope=normalized(context.owner);
    if (type.startsWith("CAB_")) {
        const auto system=type=="CAB_SYSTEM"?QString():lineSystem(context);
        return type+sep+scope+sep+system+sep+shortName(name);
    }
    return type+sep+(scope.isEmpty()?name:modelPath(name,scope));
}
bool active(const Entry& row)
{
    return !row.suppressed && row.type!="SKIPPED" && row.type!="COMMENT" && row.type!="INCOMPLETE" &&
        row.type!="EXTERNAL" && row.type!="STYLE" && row.type!="GUARD";
}
} // namespace

ImpactGraph::ImpactGraph(const Preview& preview)
{
    if (!preview.reviewOnly) {*this=ImpactGraph(preview.records);return;}
    edges=preview.reviewLinks;
    edges.resize(preview.records.size());
    for (const auto& edge:edges) count+=edge.size();
}
ImpactGraph::ImpactGraph(const QVector<Entry>& rows):edges(rows.size())
{
    QHash<QString,int> object;
    const auto index=[&](const QString& id,int row) {
        if (id.isEmpty()) return;
        auto it=object.find(id);
        if (it==object.end()) object.insert(id,row);
        else if (it.value()!=row) it.value()=-1;
    };
    for (int n=0;n<rows.size();++n) {
        const auto& row=rows[n];
        if (!active(row) || row.key.isEmpty() || row.type=="UPDATE") continue;
        index(identity(row.type,row.key,row),n);
        // 创建命令没有系统名。存在同名定义时只允许按系统内的引用查找。
        if (row.type=="CAB_CREATE")
            index(row.variant+"|"+normalized(row.owner)+"|"+shortName(normalized(row.key)),n);
    }
    static const QHash<QString,QString> fields{
        {"I","MARKER"},{"J","MARKER"},{"K","MARKER"},{"RM","MARKER"},{"R","MARKER"},{"CM","MARKER"},
        {"CENTER_MARKER","MARKER"},{"CENTER_OF_MASS_MARKER","MARKER"},{"I_MARKER_NAME","MARKER"},
        {"J_MARKER_NAME","MARKER"},{"I_MARKER","MARKER"},{"J_MARKER","MARKER"},{"R_MARKER_NAME","MARKER"},
        {"CENTER_MARKER_NAME","MARKER"},{"CORNER_MARKER","MARKER"},{"MARKER_NAME","MARKER"},
        {"PART","PART"},{"BODY","PART"},{"PART_NAME","PART"},{"FLEX_BODY","FLEX_BODY"},
        {"FLEXIBLE_BODY_NAME","FLEX_BODY"},{"JOINT","JOINT"},{"JOINTS","JOINT"},{"JOINT_NAME","JOINT"},
        {"MOTION_NAME","MOTION"},{"IGEOM","GRAPHICS"},{"JGEOM","GRAPHICS"},
        {"I_GEOMETRY_NAME","GRAPHICS"},{"J_GEOMETRY_NAME","GRAPHICS"},
        {"MATERIAL","MATERIAL"},{"MATERIAL_TYPE","MATERIAL"},{"MATERIAL_NAME","MATERIAL"},
        {"MATRICES","MATRIX"},{"CONTACT_NAME","CONTACT"},{"VARIABLE_NAME","VARIABLE"}
    };
    static const QRegularExpression call(
        R"((?:^|[^\w.])(JOINT|MOTION|CONTACT|SFORCE|VFORCE|GFORCE|VTORQ|VTORQUE|BUSHING|SPRING|VARVAL|ARYVAL|DIF1?|VR|DX|DY|DZ|DM|VX|VY|VZ|VM|AX|AY|AZ|THETA|ACCX|ACCY|ACCZ|WX|WY|WZ|WDTX|WDTY|WDTZ)\s*\(([^()]*)\))",
        QRegularExpression::CaseInsensitiveOption);
    static const QSet<QString> reactions{"JOINT","MOTION","CONTACT","SFORCE","VFORCE","GFORCE","VTORQ","VTORQUE","BUSHING","SPRING"};
    static const QRegularExpression fnField(R"(^(F[1-8]|FUNCTION|[FT][XYZ]|FUNCTION_[XYZ]|[XYZ]_(?:COMPONENT|FORCE|TORQUE)_FUNCTION|FORMULA)$)");
    for (int n=0;n<rows.size();++n) {
        const auto& row=rows[n];
        if (!active(row)) continue;
        const auto sourceOf=[&](const QString& type,const QString& key) {
            return object.value(identity(type,key,row),-1);
        };
        const auto link=[&](int from,int to) {
            if (from<0 || to<0 || from==to) return;
            auto& list=edges[from];
            if (list.isEmpty() || list.back()!=to) list.append(to);
        };
        const auto add=[&](const QString& type,const QString& key) {link(sourceOf(type,key),n);};
        if (row.type=="PINPUT" || row.type=="POUTPUT")
            for (const auto& key:splitList(column(row,"VARIABLES","VARIABLE_NAME"))) add("VARIABLE",key);
        const auto byName=[&](const QStringList& types,const QString& key) {
            if (key.isEmpty()) return;
            int found=-1;
            for (const auto& type:types) {
                const auto it=object.constFind(identity(type,key,row));
                if (it==object.cend()) continue;
                if (found>=0 || it.value()<0) return;
                found=it.value();
            }
            link(found,n);
        };
        if (row.type.startsWith("CAB_") && row.type!="CAB_CREATE" && row.type!="CAB_SYSTEM") {
            link(object.value(row.type+"|"+normalized(row.owner)+"|"+shortName(normalized(row.key)),-1),n);
            add("CAB_SYSTEM",column(row,"SYS","SYSTEM"));
            if (row.type=="CAB_ROUTE") {
                add("CAB_ANCHOR",column(row,"BEG","BEGIN"));
                add("CAB_ANCHOR",column(row,"END"));
                for (const auto& wheel:splitList(column(row,"TRA","THROUGH"))) add("CAB_PULLEY",wheel);
            } else if (row.type=="CAB_PULLEY" || row.type=="CAB_ANCHOR") {
                add("MARKER",column(row,"REF","REFERENCE"));
                if (row.type=="CAB_PULLEY") add("CAB_PROFILE",column(row,"PRO","PROFILE"));
                else add("VARIABLE",column(row,"LEN","LENGTH"));
            }
        }
        if (!row.owner.isEmpty()) {
            if (row.type=="MARKER" || row.type=="GRAPHICS")
                byName({"PART","FLEX_BODY"},row.key.section('.',0,-2));
            if (row.type=="PART" || row.type=="FLEX_BODY" || row.type=="MARKER")
                byName({"PART","MARKER","FLEX_BODY"},row.fields.value("RELATIVE_TO",row.context));
        }
        // 惯量、初速、模态初值改变同一个部件，后续约束和输出都要复核。
        if (row.type=="MASS" || row.type=="VELOCITY") link(n,sourceOf("PART",row.key));
        if (row.type=="FLEX_MODES") link(n,sourceOf("FLEX_BODY",row.key));
        for (auto it=row.fields.cbegin();it!=row.fields.cend();++it) {
            const auto type=fields.value(it.key());
            if (!type.isEmpty()) {
                if (it.key()=="VARIABLE_NAME" && row.type=="DESIGN") continue;
                for (const auto& v:splitList(it.value())) add(type,v);
            }
            if (!fnField.match(it.key()).hasMatch()) continue;
            static const QRegularExpression tableCall(R"(\b(?:AKISPL|CUBSPL)\s*\()",QRegularExpression::CaseInsensitiveOption);
            auto tables=tableCall.globalMatch(it.value());
            while (tables.hasNext()) {
                const int first=tables.next().capturedEnd();
                int depth=1,last=first;
                for (;last<it.value().size() && depth;++last) {
                    const auto c=it.value()[last];
                    if (c=='(') ++depth;
                    if (c==')') --depth;
                }
                if (!depth) add("SPLINE",splitList(it.value().mid(first,last-first-1)).value(2));
            }
            // 同时跟踪原始函数和展开后的函数，避免在常量折叠后丢失数组、变量及状态来源。
            const auto original=row.originalFields.value(it.key());
            const auto expressions=original.isEmpty() || original==it.value()?it.value():original+" "+it.value();
            auto matches=call.globalMatch(expressions);
            while (matches.hasNext()) {
                const auto hit=matches.next();
                const auto name=hit.captured(1).toUpper();
                const auto args=splitList(hit.captured(2));
                if (reactions.contains(name)) {
                    add(name=="SPRING"?"SPRINGDAMPER":name=="VTORQ"?"VTORQUE":name,args.value(0));
                    if (args.size()==4) add("MARKER",args.value(3));
                } else if (name=="DIF" || name=="DIF1") add("DIFF",args.value(0));
                else if (name=="VARVAL") add("VARIABLE",args.value(0));
                else if (name=="ARYVAL") add("ARRAY",args.value(0));
                else for (const auto& marker:args) add("MARKER",marker);
            }
        }
        for (const auto& item:row.dependsOn) {
            if (row.type=="FLEX_BODY" && item.endsWith(".mnf",Qt::CaseInsensitive)) continue;
            if (row.type=="MARKER" && row.fields.contains("FLEX_BODY") &&
                normalized(item)==normalized(column(row,"FLEX_BODY"))) continue;
            byName({"DESIGN","VARIABLE","MARKER","PART","FLEX_BODY","INSTANCE","SPLINE"},item);
        }
    }
    for (auto& list:edges) {
        std::sort(list.begin(),list.end());
        list.erase(std::unique(list.begin(),list.end()),list.end());
        count+=list.size();
    }
}

QVector<int> ImpactGraph::closure(int source,int& budget,bool& complete) const
{
    complete=true;
    QVector<int> queue;
    if (source<0 || source>=edges.size() || edges[source].isEmpty()) return queue;
    // 对有循环引用的标记点、质心和刚体按记录去重。报告保留所有直连边，
    // 限制的是全表重复展开的开销，交互查询始终能沿图完整追到末端。
    QSet<int> found{source};
    for (int i=-1;i<queue.size();++i) {
        const int head=i<0?source:queue.at(i);
        for (int id:edges[head]) {
            if (budget<=0) {complete=false;return queue;}
            --budget;
            if (found.contains(id)) continue;
            found.insert(id);
            queue.append(id);
        }
    }
    return queue;
}
QVector<int> ImpactGraph::closure(int source) const
{
    int budget=std::numeric_limits<int>::max();
    bool complete=false;
    return closure(source,budget,complete);
}
} // namespace MxMotionExt::Migration
