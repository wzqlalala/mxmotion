#include "MotionMapping_p.h"
#include "../Engine/NativeSignalTable.h"

namespace MxMotionExt::Migration {
namespace {
QJsonArray coordinates(Entry& source,const QString& key)
{
    QJsonArray values;
    for (const auto& v:splitList(field(source,key))) {
        double d=0;
        if (!number(v,d) || !std::isfinite(d)) {
            source.issue(QStringLiteral("曲线 %1 的第 %2 项缺失或数值无效").arg(key.left(1)).arg(values.size()+1));
            return {};
        }
        values.append(d);
    }
    return values;
}
}

void Mapper::collectTables()
{
    for (auto* p:rows) if (p->type=="SPLINE") {
        auto& e=*p;
        const auto key=reference(e.key);
        if (key.isEmpty() || splineTables.contains(key)) {
            e.issue("曲线名称为空或重复，请核对引用");continue;
        }
        QString allowed="X Y LINEAR_EXTRAPOLATE NAME COMMENTS SPLINE_NAME ADAMS_ID X_UNITS Y_UNITS Z_UNITS XUNITS YUNITS ZUNITS";
        int count=1;
        if (!command) while (e.fields.contains("Y_"+QString::number(count+1))) allowed+=" Y_"+QString::number(++count);
        checkFields(e,allowed);
        checkFlags(e,"LINEAR_EXTRAPOLATE");
        if (e.level==Level::Blocked) continue;
        const auto ends=field(e,"LINEAR_EXTRAPOLATE",e.flags.contains("LINEAR_EXTRAPOLATE")?"YES":"NO");
        if ((!logical(ends) && !QStringList{"NO","OFF","FALSE","0"}.contains(ends.toUpper())) ||
            (e.fields.contains("LINEAR_EXTRAPOLATE") && e.flags.contains("LINEAR_EXTRAPOLATE"))) {
            e.issue("端部外推设置重复或无效");continue;
        }
        const int id=next("splineTables");
        auto row=entity(id,displayName(e,"插值曲线",id));
        row["x"]=coordinates(e,"X");
        QJsonArray levels,values;
        for (int i=1;i<=count;++i) {
            auto y=coordinates(e,i==1?QString("Y"):"Y_"+QString::number(i));
            if (count>1 && !y.isEmpty()) {levels.append(y.at(0));y.removeAt(0);}
            values.append(y);
        }
        row["values"]=values;row["levels"]=levels;
        row["linearEnds"]=logical(ends);
        for (const auto& dim:QStringList{"X","Y","Z"}) {
            const auto unit=field(e,dim+"_UNITS "+dim+"UNITS");
            if (!unit.isEmpty()) row[dim.toLower()+"Unit"]=unit;
        }
        const auto error=MotionOcc::validateSignalTable(row);
        if (!error.isEmpty()) {e.issue(error);continue;}
        if (e.level==Level::Blocked) continue;
        splineTables.insert(key,id);
        add(e,"splineTables",row);
    }
}

// 保留原表和调用方式，避免把曲线预先折为固定时间采样的折线。
bool Mapper::tableCall(Entry& owner,QString expression,double scale,QJsonObject& function,QString& input)
{
    static const QRegularExpression call(R"(^([+\-]?)\s*(CUBSPL|AKISPL)\s*\((.*)\)$)",QRegularExpression::CaseInsensitiveOption);
    const auto match=call.match(unquote(expression).trimmed());
    if (!match.hasMatch()) return false;
    const auto args=splitList(match.captured(3));
    if ((args.size()!=3 && args.size()!=4) || args.contains(QString())) {
        owner.issue("曲线调用需要横坐标、层值、曲线和可选导数阶次");return false;
    }
    const auto key=reference(args[2]);
    if (!owner.dependsOn.contains(args[2])) owner.dependsOn<<args[2];
    const int id=splineTables.value(key,-1);
    if (id<0) {owner.issue("找不到引用的插值曲线，请核对定义和层数");return false;}
    const bool multi=!objects["splineTables"].at(id)["levels"].toArray().isEmpty();
    double order=0;
    if ((args.size()==4 && !number(args[3],order)) || (order!=0 && order!=1 && order!=2) || (order && multi)) {
        owner.issue("仅单层曲线可直接取一阶或二阶导数");return false;
    }
    QString z;
    double zero=0;
    if (!compileFormula(args[1],u.time,1.,z,multi?nullptr:&zero) || (!multi && zero!=0)) {
        owner.issue(multi?"曲线层值只能使用时间或常量":"单层曲线的层值须为零");return false;
    }
    input=args[0];
    function={{"tableId",id},{"method",match.captured(2).startsWith('C',Qt::CaseInsensitive)?"Cubic":"Akima"},
              {"order",int(order)},{"level",z},{"scale",match.captured(1)=="-"?-scale:scale}};
    return true;
}

int Mapper::tableOutput(Entry& e,const QString& expression,const QString& label,int position,const QString& port)
{
    QString input;
    QJsonObject function;
    if (!tableCall(e,expression,1.,function,input)) return -1;
    const auto id=next("plantOutputs");
    if (id>=4096) {e.issue("输出通道超过 4096 个，请分组导入");return -1;}
    const auto& table=objects["splineTables"].at(function["tableId"].toInt());
    auto row=entity(id,label.isEmpty()?displayName(e,"曲线输出",id):label);
    row["position"]=position;row["port"]=port;row["source"]=e.key;
    QString unit=table["yUnit"].toString();
    const int order=function["order"].toInt();
    if (order && !unit.isEmpty() && table.contains("xUnit"))
        unit+="/"+table["xUnit"].toString()+(order==2?"²":"");
    else if (order) unit.clear();
    row["unit"]=unit.isEmpty()?QStringLiteral("源值"):unit;
    static const QRegularExpression measurement(
        R"(^(D[XYZM]|V[XYZMR]|A[XYZ]|W[XYZ])\s*\(([^()]+)\)$)",QRegularExpression::CaseInsensitiveOption);
    const auto match=measurement.match(input);
    if (match.hasMatch()) {
        auto q=match.captured(1).toUpper();
        auto args=splitList(match.captured(2));
        const int limit=q.startsWith('A') || q=="DM" || q=="VR"?2:q.startsWith('V')?4:3;
        if (args.size()>limit || args.isEmpty() || args.contains(QString()) || args[0]=="0") {
            e.issue("曲线横坐标所用的标记点无效");return -1;
        }
        row["quantity"]=q;
        for (int n=0;n<4;++n) {
            const auto name=QStringList{"markerIId","markerJId","axisMarkerId","frameMarkerId"}[n];
            const auto arg=args.value(n);
            if (arg.isEmpty() || arg=="0") row[name]=-1;
            else {
                const auto* marker=findMarker(e,arg);
                if (!marker) return -1;
                row[name]=marker->id;
            }
        }
        const auto factor=q.startsWith('D')?1./u.length:q.startsWith('V')?u.time/u.length:q.startsWith('W')?u.time:1.;
        function["abscissa"]="x*("+QString::number(factor,'g',17)+")";
    } else {
        QString t;
        if (!compileFormula(input,u.time,1.,t)) {
            e.issue("输出曲线的横坐标需要时间函数或一个可复算的运动量");return -1;
        }
        row["quantity"]="Time";
        function["abscissa"]=t;
    }
    row["tableFunction"]=function;
    if (e.level==Level::Blocked) return -1;
    add(e,"plantOutputs",row);
    curves.append(QJsonObject{{"id",curves.size()},{"name",row["name"]},{"sourceType","plantOutputs"},
                              {"sourceId",id},{"variable","Value"},{"component",0},{"visible",true}});
    return id;
}
} // namespace MxMotionExt::Migration
