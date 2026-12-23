#include "MotionMapping_p.h"
#include "Engine/NativeMeasuredExpression.h"
#include <QRegularExpression>
#include <cmath>

namespace MxMotionExt::Migration {
// 三向矢量与六分量载荷在同一空间点形成作用和反作用。基端浮动点没有独立的刚性安装位置。
void Mapper::markerLoad(Entry& e,bool single,bool actionOnly)
{
    const bool hasForce=e.type!="VTORQUE",hasTorque=!single && e.type!="VFORCE";
    QString keys="NAME ADAMS_ID COMMENTS I I_MARKER_NAME JFLOAT J_FLOATING_MARKER_NAME J_PART_NAME J_MARKER_ID "
                 "RM REF_MARKER_NAME GENERAL_FORCE_NAME FORCE_VECTOR_NAME TORQUE_VECTOR_NAME";
    if (hasForce) keys+=" FX FY FZ FXYZ X_FORCE_FUNCTION Y_FORCE_FUNCTION Z_FORCE_FUNCTION XYZ_FORCE_FUNCTION";
    if (hasTorque) keys+=" TX TY TZ TXYZ X_TORQUE_FUNCTION Y_TORQUE_FUNCTION Z_TORQUE_FUNCTION XYZ_TORQUE_FUNCTION";
    if (!single) {
        checkFields(e,keys);
        checkFlags(e,{});
    }
    auto* action=findMarker(e,field(e,"I I_MARKER_NAME"));
    const auto axesName=field(e,single?"J J_MARKER_NAME":"RM REF_MARKER_NAME");
    auto* axes=axesName=="0"?nullptr:findMarker(e,axesName);
    if (!action || (!axes && axesName!="0")) return;
    const auto j=field(e,"JFLOAT J_FLOATING_MARKER_NAME");
    const auto base=field(e,"J_PART_NAME");
    if (!single && j.isEmpty()==base.isEmpty()) {
        e.issue(QStringLiteral("请指定唯一的反作用体或浮动标记点"));return;
    }
    int body=-1;
    Entry* origin=nullptr;
    if (single) {
        if (!axes) {e.issue("单分量力需要参考标记点");return;}
        body=axes->body;
        if (!actionOnly && (action->p-axes->p).norm()<1.e-10) {e.issue("两点重合，无法确定连线方向");return;}
    } else if (!j.isEmpty()) {
        const auto item=floating.constFind(reference(j));
        if (item==floating.cend()) {
            e.issue(QStringLiteral("未找到反力端浮动标记点，不能当作固定挂点处理"));return;
        }
        body=item.value().first;origin=item.value().second;
        if (!origin->targets.isEmpty()) {
            e.issue(QStringLiteral("同一个浮动标记点不能用于两个独立载荷"));return;
        }
    } else if (parts.contains(reference(base))) body=parts.value(reference(base)).id;
    if (body<0 || body==action->body) {
        e.issue(QStringLiteral("请检查六分量载荷的作用体和反作用体"));return;
    }
    // 各分量按首次出现顺序绑定测量，再换回源单位。同一点在不同坐标系下的测量分别保留。
    const auto formulaInput=[&](QString text,double scale,QJsonObject& result) {
        text=unquote(text).trimmed();
        if (text.isEmpty() || text.size()>4096) return false;
        static const QRegularExpression motion(
            R"(\b(DX|DY|DZ|DM|VX|VY|VZ|VM|VR|WX|WY|WZ|AX|AY|AZ|GFORCE|SFORCE|VFORCE|VTORQUE|VTORQ)\s*\(([^()]*)\))",QRegularExpression::CaseInsensitiveOption);
        auto it=motion.globalMatch(text);
        int last=0;
        QString formula;
        QJsonArray inputs;
        const auto raw=[&](int start,int size) {
            const auto sub=text.mid(start,size);
            static const QRegularExpression bare(R"(\b[xva-n]\b)",QRegularExpression::CaseInsensitiveOption);
            if (sub.contains(bare)) return false;
            formula+=sub;
            return true;
        };
        while (it.hasNext()) {
            const auto match=it.next();
            if (!raw(last,match.capturedStart()-last)) return false;
            last=match.capturedEnd();
            auto quantity=match.captured(1).toUpper();
            const auto args=splitList(match.captured(2));
            QJsonObject input;
            double factor=1.;
            if (quantity=="GFORCE" || quantity=="SFORCE" || quantity=="VFORCE" ||
                quantity=="VTORQUE" || quantity=="VTORQ") {
                if (args.size()!=4 || args[0].isEmpty() || (args[1]!="0" && args[1]!="1") || args[3].isEmpty()) return false;
                if (quantity=="VTORQ") quantity="VTORQUE";
                const int component=args[2].toInt();
                if (component<1 || component>8) return false;
                const bool moment=component>=5;
                if ((quantity=="VFORCE" && moment) || (quantity=="VTORQUE" && !moment)) return false;
                const auto name=QString(moment?"T":"F")+QStringLiteral("MXYZ").at((component-1)%4);
                const auto* axis=args[3]=="0"?nullptr:findMarker(e,args[3]);
                if (args[3]!="0" && !axis) return false;
                input={{"variable",name},{"sourceType","markerLoads"},{"sourceKey",quantity+"|"+reference(args[0])},
                       {"reaction",args[1]=="1"},{"axisMarkerId",axis?axis->id:-1}};
                factor=1./(moment?u.moment():u.force);
            } else {
                if (args.isEmpty() || args.size()>(quantity=="DM" || quantity=="VR" || quantity.startsWith('A')?2:quantity.startsWith('V')?4:3)) return false;
                input["variable"]=quantity;
                for (int n=0;n<4;++n) {
                    const auto tag=QStringList{"markerIId","markerJId","axisMarkerId","frameMarkerId"}[n];
                    const auto key=args.value(n);
                    if (key.isEmpty() || key=="0") {
                        if (n==0 || (n<args.size() && key.isEmpty())) return false;
                        input[tag]=-1;
                    } else {
                        const auto* m=findMarker(e,key);
                        if (!m) return false;
                        input[tag]=m->id;
                    }
                }
                factor=quantity.startsWith('D')?1./u.length:
                    quantity.startsWith('A')?1.:quantity.startsWith('W')?u.time:u.time/u.length;
                if (quantity.startsWith('A')) e.issue("角位移反馈按相邻输出状态连续展开，请限制单帧转角并避开投影奇点",false);
            }
            int index=0;
            while (index<inputs.size() && inputs.at(index)!=input) ++index;
            if (index>=MotionOcc::NativeMeasuredExpression::limit) return false;
            if (index==inputs.size()) inputs.append(input);
            const auto symbol=MotionOcc::NativeMeasuredExpression::symbol(index);
            formula+=factor==1.?symbol:"("+symbol+"*("+QString::number(factor,'g',17)+"))";
        }
        if (!raw(last,-1)) return false;
        QString compiled;
        if (!compileFormula(formula,u.time,scale,compiled,nullptr,true,inputs.size())) return false;
        result={{"expression",compiled},{"inputs",inputs}};
        return true;
    };
    const auto component=[&](const QString& text,double scale,QJsonObject& result) {
        QString x;
        QJsonObject table;
        if (!tableCall(e,text,scale,table,x)) return formulaInput(text,scale,result);
        if (!formulaInput(x,1.,result)) return false;
        table["abscissa"]=result.take("expression");
        result["tableFunction"]=table;
        return true;
    };
    QJsonArray list;
    for (int n=0;n<2;++n) {
        const bool torque=n==1;
        const QString prefix=torque?"T":"F",suffix=torque?"_TORQUE_FUNCTION":"_FORCE_FUNCTION";
        const bool used=torque?hasTorque:hasForce;
        const auto all=unquote(field(e,prefix+"XYZ XYZ"+suffix)).trimmed();
        QStringList split;
        if (!all.isEmpty()) {
            if (all.startsWith('[') && all.endsWith(']')) split=splitList(all.mid(1,all.size()-2));
            if (split.size()!=3) {e.issue(QStringLiteral("需要三个可独立求值的矢量分量"));return;}
        }
        for (int a=0;a<3;++a) {
            const QString axis=QStringLiteral("XYZ").mid(a,1);
            const auto source=single?(a==2?field(e,"FUNCTION"):QString("0")):field(e,prefix+axis+" "+axis+suffix);
            if (!all.isEmpty() && !source.isEmpty()) {e.issue(QStringLiteral("请勿重复定义矢量与分量"));return;}
            if (single && (a!=2 || torque)) {list.append(QJsonObject{{"expression","0"},{"inputs",QJsonArray{}}});continue;}
            QJsonObject data;
            if (!component(!used?"0":split.isEmpty()?source:split[a],torque?u.moment():u.force,data)) {
                e.issue(QStringLiteral("%1%2 的公式或测量依赖不完整。每个分量最多使用 16 个测量值")
                    .arg(torque?QStringLiteral("力矩 "):QStringLiteral("力 "),axis));return;
            }
            list.append(data);
        }
    }
    const int id=next("markerLoads");
    auto o=entity(id,displayName(e,single?(actionOnly?"单端反馈力":"两点反馈力"):hasForce&&hasTorque?"六分量载荷":hasForce?"矢量力":"矢量力矩",id));
    o["markerIId"]=action->id;
    o["baseBodyId"]=body;
    o["axisMarkerId"]=axes?axes->id:-1;
    o["components"]=list;
    o["hasForce"]=hasForce;o["hasTorque"]=hasTorque;
    if (single) {
        o["singleForce"]=true;o["actionOnly"]=actionOnly;
        o["markerJId"]=axes->id;
        scalarLoads.insert(reference(e.key),id);
    }
    if (origin) {
        origin->bind("markerLoads",id);
        o["floatingName"]=shortName(origin->key);
    }
    loadOwners.insert(id,&e);
    add(e,"markerLoads",o);
}
} // namespace MxMotionExt::Migration
