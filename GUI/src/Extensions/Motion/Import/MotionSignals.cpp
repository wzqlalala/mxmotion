#include "MotionMapping_p.h"
#include <functional>

namespace MxMotionExt::Migration {
namespace {
QStringList portVariables(const Entry& row)
{
    return splitList(field(row,"VARIABLES VARIABLE_NAME"));
}
QString parameterKey(const QString& key)
{
    return "@input/"+normalized(key);
}

const QRegularExpression& variableUse()
{
    static const QRegularExpression pattern(R"(\bVARVAL\s*\(\s*([^,\s()]+)\s*\))",
        QRegularExpression::CaseInsensitiveOption);
    return pattern;
}
void addRef(QStringList& items,const QString& name)
{
    if (!items.contains(name)) items<<name;
}
}

// 只在文本求解数据内展开有明确取值的常量。保留源定义，防止把可变的控制端口折叠成初值。
void Mapper::resolveConstants()
{
    if (command) return;
    QMap<QString,Entry*> arrays,states;
    QMap<QString,QVector<double>> lists;
    QMap<QString,double> fixed;
    for (auto* row:rows) {
        if (row->type!="ARRAY" && row->type!="DIFF") continue;
        auto& index=row->type=="ARRAY"?arrays:states;
        const QString key=reference(row->key);
        if (key.isEmpty() || index.contains(key)) {
            row->issue("数组或状态的名称缺失或重复，请核对来源位置");
            if (index.value(key)) index[key]->issue("同一名称有多条定义，无法确定引用");
            index[key]=nullptr;
            continue;
        }
        index[key]=row;
    }
    for (auto it=arrays.cbegin();it!=arrays.cend();++it) {
        auto* row=it.value();
        if (!row) continue;
        checkFields(*row,"SIZE NUMBERS NAME");
        checkFlags(*row,"IC");
        if (row->level==Level::Blocked) continue;
        const auto entries=splitList(field(*row,"NUMBERS"));
        bool ok=false;
        const int size=row->fields.contains("SIZE")?field(*row,"SIZE").toInt(&ok):entries.size();
        if ((row->fields.contains("SIZE") && !ok) || size!=entries.size() || size<1 || size>65536) {
            row->issue("常量数组的声明长度与内容不符，或超出 65536 项");
            continue;
        }
        QVector<double> items;
        QJsonArray data;
        for (const auto& text:entries) {
            double value=0;
            if (!number(text,value)) {row->issue("常量数组中存在空值或非数值项");break;}
            items<<value;data.append(value);
        }
        if (items.size()!=size) continue;
        lists.insert(it.key(),items);
        row->bind("constantArrays",constantArrays.size());
        row->notes<<QStringLiteral("保留 %1 项常量，按原顺序用于引用它们的公式").arg(size);
        constantArrays.append(QJsonObject{{"source",row->key},{"name",displayName(*row,"常量数组",constantArrays.size())},
                                          {"values",data}});
    }
    // 隐式方程 x-c=0 确定 x 恒为 c、导数为零。显式方程及含导数的方程不能这样处理。
    static const QRegularExpression constant(
        R"(^\s*DIF\s*\(\s*(\d+)\s*\)\s*-\s*([+\-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[dDeE][+\-]?\d+)?)\s*$)",
        QRegularExpression::CaseInsensitiveOption);
    for (auto it=states.cbegin();it!=states.cend();++it) {
        auto* row=it.value();
        if (!row || !row->flags.contains("IMPLICIT")) continue;
        const auto match=constant.match(field(*row,"FUNCTION"));
        if (!match.hasMatch() || reference(match.captured(1))!=it.key()) continue;
        checkFields(*row,"IC FUNCTION NAME");
        checkFlags(*row,"IMPLICIT STATIC_HOLD");
        double value=0.,initial=0.;
        if (!number(match.captured(2),value) || !number(field(*row,"IC","0"),initial) || initial!=value) {
            row->issue("恒定状态与初值不符，请核对初始条件");
            continue;
        }
        if (row->level==Level::Blocked) continue;
        fixed[it.key()]=value;
        row->bind("sourceEquations",sourceEquations.size());
        row->notes<<"隐式恒定状态按原数值展开，变化率为零";
        sourceEquations.append(QJsonObject{{"source",row->key},{"name",displayName(*row,"恒定状态",sourceEquations.size())},
            {"expression",field(*row,"FUNCTION")},{"constant",value},{"derivative",0.}});
    }
    static const QRegularExpression call(R"(\b(ARYVAL|DIF1?)\s*\(\s*([^()]*)\))",QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression function(R"(^(FUNCTION|F[1-8]|[FT][XYZ])$)");
    for (auto* row:rows) {
        for (auto it=row->fields.begin();it!=row->fields.end();++it) {
            if (!function.match(it.key()).hasMatch()) continue;
            const QString raw=it.value();
            auto matches=call.globalMatch(raw);
            int cursor=0;
            QString result;
            while (matches.hasNext()) {
                const auto hit=matches.next();
                const auto fn=hit.captured(1).toUpper();
                const auto args=splitList(hit.captured(2));
                const auto id=reference(args.value(0));
                double value=0.;
                if (fn=="ARYVAL") {
                    bool ok=false;
                    const int component=args.value(1).toInt(&ok);
                    auto list=lists.constFind(id);
                    if (!ok || args.size()!=2 || list==lists.cend() || component<1 || component>list->size()) {
                        row->issue("常量数组未定义或下标超出范围，第一项从 1 开始",row->type!="REQUEST");
                        continue;
                    }
                    value=list.value()[component-1];
                } else {
                    if (args.size()!=1 || !fixed.contains(id) || states.value(id)==row) continue;
                    if (fn=="DIF") value=fixed.value(id);
                }
                result+=raw.mid(cursor,hit.capturedStart()-cursor);
                result+="("+QString::number(value,'g',17)+")";
                cursor=hit.capturedEnd();
            }
            if (cursor) it.value()=result+raw.mid(cursor);
        }
    }
}

// 只输出的积分状态不会改变运动方程。逐项检查它的下游，任何力、驱动、控制端口或未知语句
// 引用了状态，都必须保留原有的严格校验。来源中未实现的输出作为差异列出，不伪造曲线。
void Mapper::recordPassiveStates()
{
    if (command || equations.isEmpty()) return;
    QMap<QString,Entry*> passive;
    QSet<QString> keys;
    for (auto* row:rows) if (row->type=="DIFF" && row->level==Level::Recorded && row->targets.isEmpty()) {
        const auto id=reference(row->key);
        double start=0.;
        if (equations.value(id)!=row || !row->flags.isEmpty() ||
            !number(field(*row,"IC","0"),start) || field(*row,"FUNCTION").isEmpty() ||
            field(*row,"FUNCTION").contains("USER",Qt::CaseInsensitive) ||
            row->fields.contains("ROUTINE")) continue;
        passive[id]=row;
        keys.insert(id);
    }
    if (passive.isEmpty()) return;
    static const QRegularExpression use(R"(\bDIF1?\s*\(\s*([^,()\s]+)\s*\))",QRegularExpression::CaseInsensitiveOption);
    QMap<QString,QStringList> dependencies;
    QStringList needed;
    for (auto* row:rows) {
        if (row->type=="REQUEST") continue;
        const auto owner=reference(row->key);
        const bool separate=row->type=="DIFF" && keys.contains(owner);
        for (const auto& value:row->fields) {
            auto matches=use.globalMatch(value);
            while (matches.hasNext()) {
                const auto id=reference(matches.next().captured(1));
                if (!keys.contains(id)) continue;
                if (separate) dependencies[owner]<<id;
                else needed<<id;
            }
        }
    }
    while (!needed.isEmpty()) {
        const auto id=needed.takeLast();
        if (passive.remove(id)) needed+=dependencies.value(id);
    }
    for (auto* row:passive) {
        checkFields(*row,"FUNCTION IC NAME");
        if (row->level==Level::Blocked) continue;
        row->bind("sourceEquations",sourceEquations.size());
        sourceEquations.append(QJsonObject{{"source",row->key},{"name",displayName(*row,"测量状态",sourceEquations.size())},
            {"initial",field(*row,"IC","0")},{"expression",field(*row,"FUNCTION")},{"recordedOnly",true}});
        row->issue("此状态未接入力、驱动或控制输入，已保留原方程，未生成其积分结果",false);
    }
}

void Mapper::resolveSignals()
{
    // 输入端口描述独立运行时的变量。外部控制器、子程序以及网络连接均不自动执行。
    for (auto* row:rows) if (row->type=="VARIABLE") {
        const auto key=reference(row->key);
        if (key.isEmpty() || variables.contains(key)) {
            row->issue("变量重名或缺少名称，无法确定引用的定义");
            variables[key]=nullptr;
        } else variables[key]=row;
    }
    QSet<QString> editable,assigned;
    QMap<QString,QString> inputNames;
    for (auto* group:rows) if (group->type=="PINPUT" || group->type=="POUTPUT") {
        const bool input=group->type=="PINPUT";
        checkFields(*group,input?"VARIABLES VARIABLE_NAME PLANT_INPUT_NAME ADAMS_ID COMMENTS NAME":
                               "VARIABLES VARIABLE_NAME PLANT_OUTPUT_NAME ADAMS_ID COMMENTS NAME");
        checkFlags(*group,{});
        const auto names=portVariables(*group);
        if (names.isEmpty() || names.size()>1024 ||
            group->fields.contains("VARIABLES")==group->fields.contains("VARIABLE_NAME")) {
            group->issue("端口变量列表缺失、重复或超过 1024 项");
            continue;
        }
        QJsonArray members;
        for (const auto& name:names) {
            const auto id=reference(name);
            auto* var=variables.value(id,nullptr);
            if (!var) {group->issue("端口引用的变量不存在或不唯一");continue;}
            if (input && assigned.contains(id)) {
                group->issue("多个输入位置不能同时写入同一个变量");
                continue;
            }
            checkFields(*var,"ADAMS_ID VARIABLE_NAME FUNCTION IC INITIAL_CONDITION NAME COMMENTS");
            checkFlags(*var,{});
            QJsonObject item{{"variable",var->key},{"position",members.size()+1}};
            if (var->fields.contains("IC") || var->fields.contains("INITIAL_CONDITION")) {
                if (var->fields.contains("IC") && var->fields.contains("INITIAL_CONDITION")) var->issue("变量初值定义重复");
                item["initialGuess"]=scalar(*var,"IC INITIAL_CONDITION",0,true);
            }
            if (input) {
                assigned.insert(id);
                const auto key=parameterKey(var->key);
                const auto expression=field(*var,"FUNCTION");
                double initial=0.;
                if (!number(expression,initial)) {
                    var->issue("未提供可独立使用的输入常量，请补齐外部信号或给出独立工况");
                    continue;
                }
                const auto val=options.designOverrides.value(key,initial);
                if (!std::isfinite(val)) {var->issue("输入值须为有限实数");continue;}
                const auto title=displayName(*var,"系统输入",editable.size());
                var->bind("designValues",parametersUsed.size());
                parametersUsed.append(QJsonObject{{"name",key},{"label",title},{"port",true},{"value",val},
                    {"unit","源模型单位"},{"initial",initial},{"expression",expression},{"derived",false},{"integer",false}});
                editable.insert(key);
                evaluatedVariables[id]=QString::number(val,'g',17);
                inputNames.insert(id,key);
                item["value"]=val;
                item["parameter"]=key;
            }
            members.append(item);
        }
        group->bind("ports",ports.size());
        ports.append(QJsonObject{{"source",group->key},{"input",input},{"members",members}});
        group->issue(input?"按原顺序保留独立输入值，可在模型参数中修改，未接入外部控制器":
            "按原顺序保存系统输出曲线，未生成线性化状态矩阵",false);
    }
    for (const auto& key:options.designOverrides.keys())
        if (key.startsWith("@input/") && !editable.contains(key)) out.errors<<"待修改的系统输入已不存在，请重新检查模型";
    // 仅在受支持的数值字段里展开代数依赖。保留原始表达式，限制循环、深度和展开总量。
    QSet<QString> visiting;
    int budget=8*1024*1024;
    std::function<QString(Entry&,const QString&,const QString&)> expand;
    expand=[&](Entry& owner,const QString& source,const QString& attribute) {
        if (source.size()>4096 || visiting.size()>32 || budget<=0) {
            owner.issue("变量表达式过长或嵌套过深，请拆分后再导入");
            return QString{};
        }
        auto matches=variableUse().globalMatch(source);
        QString result;
        int first=0;
        while (matches.hasNext()) {
            const auto call=matches.next();
            const auto id=reference(call.captured(1));
            auto* var=variables.value(id,nullptr);
            if (!var || visiting.contains(id)) {
                owner.issue(var?"变量存在循环引用，需核对代数方程":"变量不存在或定义不唯一");
                return QString{};
            }
            if (!evaluatedVariables.contains(id)) {
                checkFields(*var,"ADAMS_ID VARIABLE_NAME FUNCTION IC INITIAL_CONDITION NAME COMMENTS");
                checkFlags(*var,{});
                visiting.insert(id);
                const auto val=expand(*var,field(*var,"FUNCTION"),"FUNCTION");
                visiting.remove(id);
                if (val.isEmpty()) {var->issue("变量的运行公式无法独立求值");return QString{};}
                evaluatedVariables.insert(id,val);
            }
            const auto body=evaluatedVariables.value(id);
            const bool sole=call.capturedStart()==0 && call.capturedEnd()==source.size();
            result+=source.mid(first,call.capturedStart()-first);
            result+=sole?body:"("+body+")";
            if (result.size()>4096 || (budget-=body.size())<0) {
                owner.issue("变量展开量超出限制，请简化重复引用");
                return QString{};
            }
            first=call.capturedEnd();
            addRef(owner.dependsOn,var->key);
            const auto tail=source.mid(call.capturedEnd()).trimmed();
            const bool component=(owner.type=="VFORCE" || owner.type=="VTORQUE" || owner.type=="GFORCE") &&
                (attribute.size()==2 || attribute.endsWith("_FORCE_FUNCTION") || attribute.endsWith("_TORQUE_FUNCTION")) &&
                call.capturedStart()==0 && (sole || tail.startsWith('-') || tail.startsWith('+'));
            if (inputNames.contains(id) && ((sole && owner.type=="SFORCE") || component)) {
                const auto dof=field(owner,"TYPE_OF_FREEDOM",owner.flags.value(0)).toUpper();
                const bool torque=component?(attribute.startsWith('T') || attribute.endsWith("_TORQUE_FUNCTION")):dof.startsWith("ROT");
                const auto unit=torque?(u.moment()==1?"N·mm":u.moment()==1000?"N·m":"源模型单位"):
                                       (u.force==1?"N":u.force==1000?"kN":"源模型单位");
                for (int n=0;n<parametersUsed.size();++n) {
                    auto p=parametersUsed.at(n).toObject();
                    if (p["name"]!=inputNames.value(id)) continue;
                    if (p.contains("quantity") && p["quantity"].toBool()!=torque) {
                        owner.issue("同一输入直接用于力和力矩，请确认单位与转换系数");
                    }
                    p["unit"]=unit;p["quantity"]=torque;parametersUsed[n]=p;
                }
            }
        }
        return result+source.mid(first);
    };
    static const QRegularExpression numericField(
        R"(^(?:FUNCTION|FUNCTION_[XYZ]|[FT][XYZ]|[FT]XYZ|[XYZ]_(?:FORCE|TORQUE|COMPONENT)_FUNCTION|XYZ_(?:FORCE|TORQUE)_FUNCTION)$)");
    for (auto* row:rows) {
        if (!QStringList{"SFORCE","VFORCE","VTORQUE","GFORCE","MOTION","GCON","DIFF"}.contains(row->type)) continue;
        for (auto it=row->fields.begin();it!=row->fields.end();++it) {
            if (!numericField.match(it.key()).hasMatch() || !it.value().contains(variableUse())) continue;
            const auto value=expand(*row,unquote(it.value()).trimmed(),it.key());
            if (value.isEmpty()) row->issue("无法解析运行变量，请复核所依赖的函数");
            else it.value()=value;
        }
    }
    for (auto it=evaluatedVariables.cbegin();it!=evaluatedVariables.cend();++it) {
        auto* v=variables.value(it.key());
        if (!v || assigned.contains(it.key())) continue;
        v->notes<<"公式已展开至依赖它的载荷或运动方程";
        v->bind("runtimeVariables",runtimeVariables.size());
        runtimeVariables.append(QJsonObject{{"source",v->key},{"expression",field(*v,"FUNCTION")}});
    }
}

// 结果请求可直接使用两点测量。与系统端口共用同一套已收敛的标记点时程。
int Mapper::motionOutput(Entry& owner,const QString& text,const QString& name)
{
    static const QRegularExpression pattern(
        R"(^(D[XYZM]|V[XYZMR]|ACC[XYZ]|A[XYZ]|W[XYZ]|WDT[XYZ]|THETA)\s*\(([^()]+)\)$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto match=pattern.match(unquote(text).trimmed());
    if (!match.hasMatch()) return -1;
    const auto q=match.captured(1).toUpper();
    const auto values=splitList(match.captured(2));
    const auto max=q.startsWith('A') && !q.startsWith("ACC") || q=="THETA" || q=="DM" || q=="VR"?2:q.startsWith('V')?4:3;
    if (values.isEmpty() || values[0]=="0" || values.contains(QString()) || values.size()>max) return -1;
    const auto id=next("plantOutputs");
    if (id>=4096) {owner.issue("运动测量通道超过 4096 个，请分组导入");return -1;}
    auto row=entity(id,name);
    for (int i=0;i<4;++i) {
        const auto key=reference(values.value(i));
        const auto attr=QStringList{"markerIId","markerJId","axisMarkerId","frameMarkerId"}[i];
        if (key.isEmpty() || key=="0") row[attr]=-1;
        else {
            const auto found=markers.constFind(key);
            if (found==markers.cend()) return -1;
            row[attr]=found->id;
        }
    }
    row["source"]=owner.key;row["quantity"]=q;
    row["unit"]=q.startsWith("ACC")?"mm/s²":q.startsWith("WDT")?"rad/s²":
                q.startsWith('W')?"rad/s":q.startsWith('V')?"mm/s":q.startsWith('D')?"mm":"rad";
    if (q=="AX" || q=="AY" || q=="AZ") owner.issue("角位移按相邻帧连续展开，单帧相对转角须小于半转",false);
    add(owner,"plantOutputs",row);
    curves.append(QJsonObject{{"id",curves.size()},{"name",name},{"sourceType","plantOutputs"},
                              {"sourceId",id},{"variable","Value"},{"component",0},{"visible",true}});
    return id;
}

void Mapper::buildSignalOutputs()
{
    static const QRegularExpression kinematic(
        R"(^(D[XYZM]|V[XYZMR]|ACC[XYZ]|A[XYZ]|W[XYZ]|WDT[XYZ]|THETA|DIF1?)\s*\(([^()]+)\)$)",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression reaction(
        R"(^(JOINT|VFORCE|VTORQ|VTORQUE|GFORCE|SFORCE|CONTACT)\s*\(\s*([^(),\s]+)\s*,\s*([01])\s*,\s*([234678])\s*,\s*([^(),\s]+)\s*\)$)",
        QRegularExpression::CaseInsensitiveOption);
    QMap<QString,int> loads;
    for (const auto* row:rows) if ((row->type=="VFORCE" || row->type=="VTORQUE" || row->type=="GFORCE") &&
        row->targets.size()==1 && row->targets[0].startsWith("markerLoads/"))
        loads[row->type+"|"+reference(row->key)]=row->targets[0].section('/',1).toInt();
    for (auto* group:rows) if (group->type=="POUTPUT" && group->level!=Level::Blocked) {
        int position=0;
        for (const auto& name:portVariables(*group)) {
            ++position;
            const auto key=reference(name);
            auto* var=variables.value(key,nullptr);
            if (!var) continue;
            if (portResults.contains(key)) {group->bind("plantOutputs",portResults[key]);continue;}
            if (portResults.size()>=4096) {group->issue("输出通道超过 4096 个，请分组导入");break;}
            const auto text=field(*var,"FUNCTION").trimmed();
            const int curve=tableOutput(*var,text,{},position,group->key);
        if (curve>=0) {
            group->bind("plantOutputs",curve);
            portResults.insert(key,curve);
            continue;
        }
        const auto kin=kinematic.match(text),force=reaction.match(text);
            const auto id=next("plantOutputs");
            auto row=entity(id,displayName(*var,QStringLiteral("系统输出"),id));
            row["position"]=position;
            row["port"]=group->key;
            row["source"]=var->key;
            const auto marker=[&](const QString& value) {
                if (value.isEmpty() || value=="0") return -1;
                const auto* m=findMarker(*var,value);
                return m?m->id:-1;
            };
            QString unit;
            if (kin.hasMatch()) {
                const auto q=kin.captured(1).toUpper();
                const auto args=splitList(kin.captured(2));
                const bool state=q.startsWith("DIF");
                const int maxArgs=state?1:q.startsWith('A') || q=="THETA" || q=="DM" || q=="VR"?2:q.startsWith('V')?4:3;
                if (args.isEmpty() || args.size()>maxArgs || args[0]=="0" || args.contains(QString())) {
                    var->issue("输出标记点或状态引用不完整");continue;
                }
                row["quantity"]=q;
                if (state) {
                    const int target=stateSprings.value(reference(args[0]),-1);
                    if (target<0) {var->issue("系统输出引用了未绑定的微分状态");continue;}
                    row["targetId"]=target;
                    const bool forceState=objects["springs"].at(target)["axialState"].toObject()["quantity"]=="Force";
                unit=forceState?(q=="DIF"?"N":"N/s"):(q=="DIF"?"mm":"mm/s");
                } else {
                    row["markerIId"]=marker(args[0]);
                    row["markerJId"]=marker(args.value(1));
                    row["axisMarkerId"]=marker(args.value(2));
                    row["frameMarkerId"]=marker(args.value(3));
                    unit=q.startsWith("ACC")?"mm/s²":q.startsWith("WDT")?"rad/s²":
                         q.startsWith('W')?"rad/s":q.startsWith('V')?"mm/s":q.startsWith('D')?"mm":"rad";
                    if (q=="AX" || q=="AY" || q=="AZ")
                        var->issue("角位移按相邻帧连续展开，请确保单帧绕轴转角小于半转并避开投影奇点",false);
                }
            } else if (force.hasMatch()) {
                const auto q=force.captured(1).toUpper();
                const auto target=reference(force.captured(2));
                const auto code=force.captured(4).toInt();
                const bool moment=code>4;
                const auto end=force.captured(3)=="0"?"I":"J";
                const QString type=q=="JOINT"?"joints":q=="CONTACT"?"contacts":q=="SFORCE" && !scalarLoads.contains(target)?"springs":"markerLoads";
                const int ref=q=="JOINT"?joints.value(target,-1):q=="CONTACT"?contacts.value(target,-1):
                              q=="SFORCE"?scalarLoads.value(target,stateForces.value(target,-1)):
                              loads.value((q=="VTORQ"?QString("VTORQUE"):q)+"|"+target,-1);
                if (ref<0 || (q=="VFORCE" && moment) || ((q=="VTORQ" || q=="VTORQUE") && !moment) ||
                    (q=="SFORCE" && moment)) {
                    var->issue("输出未唯一对应受力元件或指定分量不适用");continue;
                }
                row["quantity"]=moment?"Torque":"Force";
                row["targetType"]=type;row["targetId"]=ref;row["end"]=end;
                row["component"]=code-(moment?6:2);
                row["axisMarkerId"]=marker(force.captured(5));
                unit=moment?"N·mm":"N";
            } else {
                var->issue("系统输出公式尚不能复算，请核查其标记点、分量和所需的运行环境");
                continue;
            }
            bool numeric=false;
            var->key.toLongLong(&numeric);
            if (numeric && !var->fields.contains("NAME")) {
                const auto q=row["quantity"].toString();
                const QMap<QString,QString> label{{"D","位移"},{"V","速度"},{"A","角位移"},{"W","角速度"},
                    {"ACC","加速度"},{"WDT","角加速度"},{"Force","力"},{"Torque","力矩"},{"THETA","章动角"},
                    {"DM","距离"},{"VR","分离速度"},{"VM","速率"},{"DIF","状态长度"},{"DIF1","状态变化率"}};
                const bool load=q=="Force" || q=="Torque";
                const auto direction=load?QString("XYZ").mid(row["component"].toInt(),1):q.right(1);
                auto description=label.value(q,label.value(q.left(q.size()-1))+" "+direction);
            if (q=="DIF" && unit=="N") description="力状态";
                if (load) description+=" "+row["end"].toString()+" "+direction;
                row["name"]=QStringLiteral("输出 %1 · %2").arg(id+1).arg(description);
            }
            row["unit"]=unit;
            if (var->level==Level::Blocked) continue;
            add(*var,"plantOutputs",row);
            group->bind("plantOutputs",id);
            portResults.insert(key,id);
            curves.append(QJsonObject{{"id",curves.size()},{"name",row["name"]},{"sourceType","plantOutputs"},
                {"sourceId",id},{"variable","Value"},{"component",0},{"visible",true}});
        }
    }
    // 未声明端口的曲线变量也可以作为独立结果，后续请求复用同一通道。
    for (auto* v:rows) if (v->type=="VARIABLE" && v->level!=Level::Blocked && !portResults.contains(reference(v->key))) {
        const auto text=field(*v,"FUNCTION").trimmed();
        if (!text.contains("SPL(",Qt::CaseInsensitive) && !text.contains("SPL ",Qt::CaseInsensitive)) continue;
        checkFields(*v,"ADAMS_ID VARIABLE_NAME FUNCTION IC INITIAL_CONDITION NAME COMMENTS");
        checkFlags(*v,{});
        const int id=tableOutput(*v,text,{});
        if (id>=0) portResults.insert(reference(v->key),id);
    }
}
} // namespace MxMotionExt::Migration
