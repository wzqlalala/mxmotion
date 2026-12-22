#include "NativePhysicalInput.h"
#include "NativeEvaluationError.h"
#include "NativeMeasurements.h"
#include "NativeMeasurementSignals.h"
#include "MotionVelocityCurveForce.h"
#include "motion/physics/PhysicalExpression.h"
#include "motion/physics/LoadsBody.h"
#include "motion/physics/LoadContainer.h"
#include "motion/physics/LinkTSDA.h"
#include "motion/physics/LinkRSDA.h"
#include "motion/physics/Force.h"
#include <QRegularExpression>

namespace MotionOcc {
namespace {
namespace m=motion::measure;
using F=m::PhysicalExpression;
using Q=m::Quantity;
using C=m::Component;
struct Variable {
    PhysicalInputVariable info;
    NativeMeasure spec;
    C component=C::Scalar;
};
using Catalog=QMap<QString,Variable>;
[[noreturn]] void failInput(const QString& message){ throw std::invalid_argument(message.toStdString()); }
QString inputError(const std::exception& ex) {
    QString s=measurementDiagnostic(ex);
    auto display=[](QString u) {
        static const QMap<QString,QString> names{{"1","无量纲"},{"N","力"},{"mN","力"},{"N*m","力矩"},{"N·mm","力矩"},
            {"mN*mm","力矩"},{"mm","长度"},{"m","长度"},{"s","时间"},{"mm/s","速度"},{"m/s","速度"},
            {"mm/s^2","加速度"},{"deg","角度"},{"°","角度"},{"deg/s","角速度"},{"rad","角度"},{"V","电压"},
            {"A","电流"},{"W","功率"},{"Pa","压力"},{"MPa","压力"},{"N/mm","刚度"},{"L/min","流量"},
            {"mm^2","面积"},{"m^2","面积"},{"kg/m^3","密度"},{"kg","质量"}};
        const auto name=names.value(u);
        if(u=="1" || u.isEmpty()) return QString("无量纲");
        u.replace('*',QString("·")).replace("^2","²").replace("^3","³").replace("deg","°");
        return name.isEmpty()?u:name+"（"+u+"）";
    };
    const auto mismatch=s.indexOf("output dimension mismatch: ");
    if(mismatch>=0) {
        const auto terms=s.mid(mismatch+QString("output dimension mismatch: ").size()).split(" <- ");
        if(terms.size()==2) {
            QString hint;
            if((terms[0]=="N" || terms[0]=="mN") && terms[1]=="N*m")
                hint="。若需由力矩求力，请除以有效力臂";
            else if(terms[1]=="1") hint="。请在系数或常数后注明单位";
            else if(terms[0]=="1") hint="。请除以同量纲的基准值";
            return s.left(mismatch)+"量纲不符。输入为"+display(terms[1])+"，此处需要"+display(terms[0])+hint+"。";
        }
    }
    const auto incompatible=QRegularExpression("dimension mismatch: ([^ ]+) != ([^ ]+)").match(s);
    if(incompatible.hasMatch())
        s.replace(incompatible.captured(0),"量纲不一致，不能直接组合"+display(incompatible.captured(1))+"和"+display(incompatible.captured(2)));
    return s.replace("output dimension mismatch: ","结果量纲应为 ").replace("dimension mismatch","量纲不一致")
        .replace("invalid unit group: ","请检查单位括号和乘除符号 ").replace("invalid unit exponent: ","单位指数无效 ")
        .replace("invalid unit scale","单位倍率超出范围")
        .replace("unknown unit: ","未知单位 ").replace("unknown variable ","未找到变量 ")
        .replace("expected operand","此处缺少数值或变量").replace("division by zero","分母为零")
        .replace("non-finite operand","计算超出定义域").replace("unexpected character","此处有多余字符或缺少运算符")
        .replace("unknown function or argument count ","函数名或参数数量有误 ")
        .replace("invalid step interval","分段终点必须大于起点").replace("invalid clamp interval","限幅下限不能高于上限")
        .replace("invalid number","数字无效").replace("expected variable","请检查变量名或运算符")
        .replace("missing unit","单位括号不完整").replace("expression too long","表达式过长")
        .replace("expected ","缺少 ").replace("non-finite expression result","计算结果无效")
        .replace("dimension exponent too large","量纲指数过大").replace("history unavailable","此处不支持上一步输入")
        .replace("table axis must increase","曲线横坐标必须严格递增").replace("too many table rows","曲线超过 32768 行")
        .replace("table requires two rows","曲线至少需要两行数据").replace("outside table range","超出试验曲线范围")
        .replace("constant initial value required","历史初值必须为常量").replace("atan2 origin","两个分量均为零，方向未定义")
        .replace("expression complexity limit","表达式嵌套过深或项数过多")
        .replace("sqrt requires even dimensions","开方项的各量纲指数应为偶数");
}
QString title(const QJsonObject& o) {
    return o.value("name").toString(QStringLiteral("对象 %1").arg(o.value("id").toInt()));
}

Catalog catalog(const NativeMotionDocument& doc,bool accepted=false) {
    Catalog c;
    auto add=[&](const QString& name,const QString& label,const QString& category,
                 const NativeMeasure& spec,const QString& defComp,bool enabled) {
        QString reason;
        if (!enabled) reason=QStringLiteral("该测量已停用");
        else if(!accepted && spec.expression.isEmpty() && m::availability(spec.quantity)==m::Availability::Recorded)
            reason=QStringLiteral("仅在已接受的结果中提供，不能直接反馈到当前迭代");
        else if(!accepted && m::availability(spec.quantity)==m::Availability::Acceleration)
            reason=QStringLiteral("当前步加速度尚未确定，不能直接反馈");
        const bool vec=m::isVector(spec.quantity);
        auto insert=[&](QString key,QString display,QString comp) {
            Variable v;
            v.info={key,display,nativeMeasureUnit(spec),category,reason};
            v.info.canDelay=enabled && !accepted && spec.expression.isEmpty();
            v.spec=spec;
            v.component=nativeComponent(spec,comp);
            c.insert(key,v);
        };
        if (!vec) insert(name,label,{});
        else {
            for(const auto& part:QStringList{"X","Y","Z","Mag"})
                insert(name+"_"+part,label+" · "+(part=="Mag"?QStringLiteral("模值"):part),part);
            if (!defComp.isEmpty() && defComp!="All")
                insert(name,label+" · "+(defComp=="Magnitude"?QStringLiteral("模值"):defComp),defComp);
        }
    };
    for(const auto& item:doc.collection("sensors")) {
        auto o=item.toObject();
        const QString token="S"+QString::number(o.value("id").toInt());
        try {
            add(token,title(o),QStringLiteral("测量"),nativeMeasure(o,&doc),
                o.value("componentMode").toString("Magnitude"),o.value("enabled").toBool(true));
        } catch(const std::exception& ex) {
            Variable v;
            v.info={token,title(o),{},QStringLiteral("测量"),inputError(ex)};
            c.insert(token,v);
        }
    }
    for(const auto& kind:QStringList{"bodies","markers"}) {
        const bool isBody=kind=="bodies";
        for(const auto& item:doc.collection(kind)) {
            const auto o=item.toObject();
            const int id=o.value("id").toInt();
            const QString key=(isBody?"B":"M")+QString::number(id);
            NativeMeasure spec;
            spec.a.body=isBody?id:o.value("bodyId").toInt(-1);
            if (!isBody) {
                const auto v=o.value("localPosition").toObject();
                // 工程中的 localPosition 沿用初始装配坐标。引擎的随体点以实际质心为原点。
                const auto center=doc.entity("bodies",spec.a.body).value("centerOfMass").toObject();
                spec.a.local_mm={v["x"].toDouble()-center["x"].toDouble(),
                                 v["y"].toDouble()-center["y"].toDouble(),
                                 v["z"].toDouble()-center["z"].toDouble()};
                spec.kind="markers";spec.source=id;spec.variable="Position";
            }
            const auto group=isBody?QStringLiteral("运动体"):QStringLiteral("标记点");
            spec.quantity=Q::Position;
            const bool active=o.value("enabled").toBool(true) &&
                (isBody || spec.a.body<0 || doc.entity("bodies",spec.a.body).value("enabled").toBool(true));
            add(key+"_P",title(o)+QStringLiteral(" · 坐标"),group,spec,{},active);
            spec.quantity=Q::Velocity;
            if(!isBody) spec.variable="Velocity";
            add(key+"_V",title(o)+QStringLiteral(" · 速度"),group,spec,{},active);
            if (isBody) {
                spec.quantity=Q::AngularVelocity;
                add(key+"_W",title(o)+QStringLiteral(" · 角速度"),group,spec,{},active);
                spec.quantity=Q::EulerYXZ;
                add(key+"_R",title(o)+QStringLiteral(" · 转角"),group,spec,{},active);
                if(active && o.value("isCustomMassProps").toBool() && o.value("mass").isDouble()) {
                    Variable v;
                    v.info={key+"_mass",title(o)+QStringLiteral(" · 质量"),"kg",group,{},true,o.value("mass").toDouble()};
                    c.insert(v.info.key,v);
                }
            }
        }
    }
    for(const auto& kind:QStringList{"joints","drives"}) {
        const bool joint=kind=="joints";
        for(const auto& item:doc.collection(kind)) {
            const auto row=item.toObject();
            const auto id=row.value("id").toInt(-1);
            const auto jt=row.value("jointType").toString();
            const bool active=row.value("enabled").toBool(true);
            const bool effort=row.value("controlMode")=="Force" || row.value("controlMode")=="Torque";
            const auto group=joint?QStringLiteral("运动副"):QStringLiteral("驱动");
            auto push=[&](QString var,QString name) {
                QJsonObject o{{"sensorType",joint?"JointReaction":"DriveActuation"},
                    {joint?"targetJointId":"targetDriveId",id},{"variable",var}};
                const auto key=(joint?"J":"D")+QString::number(id)+"_"+var;
                const auto label=title(row)+" · "+name;
                // 半成品副可能尚未指定有效轴。只禁用受影响的通道，允许用户打开函数并修复引用。
                try {
                    add(key,label,group,nativeMeasure(o,&doc),{},active);
                } catch(const std::bad_alloc&) {throw;}
                  catch(const std::exception& error) {
                    Variable v;
                    v.info={key,label,{},group,inputError(error)};
                    c.insert(key,v);
                }
            };
            push("ReactionForce","反力");
            push("ReactionTorque","反力矩");
            if(joint) {
                if(jt=="Spherical" && active) push("SwingAngle","球铰摆角");
                if(jt=="Revolute" || jt=="Translational") {push("JointCoordinate","坐标");push("JointRate","速度");}
            } else {
                push("ActuationForce","驱动力"); push("ActuationTorque","驱动力矩");
                push(effort?"Coordinate":"ImposedValue","坐标");
                push(effort?"Rate":"ImposedSpeed","速度");
                push(effort?"CoordinateAcceleration":"ImposedAcc","加速度");
            }
        }
    }
    for(const auto& field:nativeSignalVariables(doc)) {
        add(field.token,field.name+" · "+field.title,field.group,
            outputMeasure(doc,field.kind,field.id,field.variable),{},true);
    }
    for (const auto& value:doc.root.value("globalParameters").toArray()) {
        const auto o=value.toObject();
        const QString name=o.value("name").toString();
        if(!QRegularExpression("^[A-Za-z_][A-Za-z0-9_]*$").match(name).hasMatch()) continue;
        Variable v;
        v.info={"P_"+name,name,o.value("unit").toString(),QStringLiteral("全局参数"),{},true,o.value("value").toDouble()};
        if(!o.value("value").isDouble() || c.contains(v.info.key))
            v.info.unavailable=QStringLiteral("参数值缺失或重名");
        c.insert(v.info.key,v);
    }
    return c;
}

struct SpringState { double x=0, v=0; };
F compile(const QString& expr,const QString& unit,const Catalog& vars,
          const std::shared_ptr<const m::View>& live,const QMap<QString,double>* test,
          QStringList* used,bool permitFeedback,std::shared_ptr<SpringState> spring,
          NativeMotionSystem* history=nullptr,NativeMeasureReader reader={},bool accepted=false,
          QStringList ancestors={},std::shared_ptr<int> budget={},std::shared_ptr<double> localTime={}) {
    if(!budget) budget=std::make_shared<int>(256);
    if(--*budget<0 || ancestors.size()>32) failInput("测量引用层级过深或关联过多。");
    const QString output=unit.trimmed();
    return F(expr.toStdString(),output.toStdString(),[&](const std::string& token)->F::Binding {
        const QString key=QString::fromStdString(token);
        if (used && !used->contains(key)) used->append(key);
        if(accepted && ancestors.isEmpty() && key=="tau") {
            if(test && !test->contains(key)) failInput("请指定局部时间 tau 的试算值。");
            return {"s",[test,localTime](double){return localTime?*localTime:test?test->value("tau"):0.;}};
        }
        if (spring && (key=="x" || key=="v")) {
            const bool torque=output.contains("·") || output.contains('*');
            const std::string u=key=="x" ? (torque?"deg":"mm") : (torque?"deg/s":"mm/s");
            if(live) return {u,[spring,key](double){return key=="x"?spring->x:spring->v;}};
            if(test && !test->contains(key)) failInput(QStringLiteral("请指定试算值 %1").arg(key));
            return {u,[test,key](double){return test ? test->value(key) : 0.;}};
        }
        auto it=vars.constFind(key);
        if(it==vars.constEnd()) failInput(QStringLiteral("未找到变量 %1，请检查测量和对象编号。").arg(key));
        const auto& v=it.value();
        if (!v.info.unavailable.isEmpty()) failInput(key+" · "+v.info.unavailable+(v.info.canDelay && permitFeedback?"，可使用 prev 指定初值。":""));
        const auto u=v.info.unit.toStdString();
        if (v.info.constant) return {u,[value=v.info.value](double){return value;}};
        if (!permitFeedback) failInput(QStringLiteral("目标指令不能直接引用当前状态 %1，请通过时序条件或控制器接入。").arg(key));
        if(!v.spec.expression.isEmpty()) {
            if(ancestors.contains(key)) failInput("测量循环引用 "+(ancestors+QStringList{key}).join(" → "));
            auto sub=compile(v.spec.expression,v.info.unit,vars,live,nullptr,nullptr,true,{},nullptr,reader,
                             accepted,ancestors+QStringList{key},budget);
            if(!test) return {u,[program=std::move(sub)](double t){return program(t);}};
        }
        if(reader) {
            return {u,[reader,spec=v.spec,axis=v.component](double t){return reader(spec,axis,t);}};
        }
        if(live) {
            return {u,[live,spec=v.spec,axis=v.component](double) {
                return m::evaluate(spec,*live).select(axis)*nativeMeasureScale(spec);
            }};
        }
        if(test && !test->contains(key)) failInput(QStringLiteral("请指定试算值 %1").arg(key));
        return {u,[test,key](double){return test ? test->value(key) : 0.;}};
    },[&](const std::string& token,const m::Dimension& dim,double value,bool zero)->F::Binding {
        const auto key=QString::fromStdString(token);
        if(accepted || !permitFeedback) failInput("此处使用已完成的测量值或预设指令，不支持 prev。");
        auto it=vars.constFind(key);
        if(it==vars.constEnd()) failInput("未找到历史变量 "+key);
        const auto& v=it.value();
        if(!v.info.canDelay) failInput(key+" · 请选择启用的原始测量或物理量作为历史输入。");
        if(used && !used->contains(key)) used->append(key);
        const auto u=v.info.unit.toStdString();
        const auto spec=m::Unit::parse(u);
        if(!zero && !(dim==spec.dim)) failInput(key+" · 历史初值的单位应为 "+v.info.unit);
        const double initial=value/spec.scale;
        if(!std::isfinite(initial)) failInput(key+" · 历史初值无效。");
        if(history) {
            auto state=std::make_shared<m::PreviousSample>(initial);
            history->acceptMeasurements.emplace_back([history,state,s=v.spec,axis=v.component](double t) {
                state->accept(t,m::evaluate(s,recordedView(*history,t)).select(axis)*nativeMeasureScale(s));
            });
            return {u,[state](double){return state->read();}};
        }
        return {u,[test,key,initial](double){return test?test->value(key,initial):initial;}};
    });
}

struct InputOrigin {
    QString kind,name;
    int id=-1;
    double value(const F& fn,double t) const {
        try {return fn(t);}
        catch (const std::bad_alloc&) {throw;}
        catch (const std::exception& ex) {
            throw NativeEvaluationError(kind,id,QString("%1 · 函数在 t=%2 s 无法求值，%3")
                .arg(name).arg(t,0,'g',12).arg(inputError(ex)));
        }
    }
};
class InputFunction final : public motion::MotionFunction {
  public:
    InputOrigin source;
    InputFunction(F program,InputOrigin origin):source(std::move(origin)),f(std::move(program)){}
    InputFunction* Clone() const override {return new InputFunction(*this);}
    double Get_y(double t) const override {return source.value(f,t);}
    F f;
};
struct ScalarInput final : motion::MotionLoadBodyBodyScalarForce::ForceFunctor,
                           motion::MotionLoadBodyBodyScalarTorque::TorqueFunctor {
    InputOrigin source;
    ScalarInput(F program,InputOrigin origin):source(std::move(origin)),f(std::move(program)){}
    double evaluate(double t,double,double) override {return source.value(f,t);}
    F f;
};
struct SpringInput final : motion::MotionLinkTSDA::ForceFunctor, motion::MotionLinkRSDA::TorqueFunctor {
    std::shared_ptr<SpringState> state=std::make_shared<SpringState>();
    std::unique_ptr<F> force,damping;
    InputOrigin source;
    double k=0,c=0;
    double compute(double t,double x,double v,double angleScale) {
        state->x=x*angleScale;
        state->v=v*angleScale;
        return (force?source.value(*force,t):(-k*x-c*v))+(damping?source.value(*damping,t):0.);
    }
    double evaluate(double t,double rest,double length,double v,const motion::MotionLinkTSDA&) override {
        return compute(t,length-rest,v,1);
    }
    double evaluate(double t,double angle,double v,const motion::MotionLinkRSDA& link) override {
        return compute(t,angle-link.GetRestAngle(),v,57.29577951308232);
    }
};
} // namespace

bool applyGlobalParameters(NativeMotionDocument& doc,const QJsonArray& rows,QString& error,int& badRow) {
    error.clear();
    QSet<QString> reserved{"pi","e","t","time","tau","prev"};
    QSet<QString> previous,names;
    QMap<QString,QString> rename;
    for(const auto& v:doc.root.value("globalParameters").toArray()) previous.insert(v.toObject().value("name").toString());
    badRow=-1;
    for(const auto& v:rows) {
        ++badRow;
        const auto row=v.toObject();
        const auto name=row.value("name").toString();
        if(!QRegularExpression("^[A-Za-z_][A-Za-z0-9_]*$").match(name).hasMatch() || names.contains(name) || reserved.contains(name)) {
            error="请填写唯一的参数符号，以字母或下划线开头，不使用时间和数学常量名。";
            return false;
        }
        names.insert(name);
        const auto old=row.value("originalName").toString();
        if(!old.isEmpty() && previous.contains(old) && old!=name) rename[old]=name;
    }
    // 逐个标识符替换，避免连锁替换、近似名称或括号中的物理单位被误改。
    auto migrate=[&](const QString& text,bool model) {
        static const QRegularExpression token(R"(\[[^\]]*\]|\b([A-Za-z_][A-Za-z0-9_]*)\b(?!\s*\())");
        auto iter=token.globalMatch(text);
        int begin=0;
        QString result;
        while(iter.hasNext()) {
            auto match=iter.next();
            auto key=match.captured(1);
            if(key.isEmpty() || (model && !key.startsWith("P_"))) continue;
            if(model) key.remove(0,2);
            if(!previous.contains(key)) continue;
            const auto next=rename.value(key,key);
            if(!names.contains(next)) failInput("参数 "+key+" 仍被引用，请先移除对它的引用。");
            result+=text.mid(begin,match.capturedStart()-begin)+(model?"P_":"")+next;
            begin=match.capturedEnd();
        }
        return result+text.mid(begin);
    };
    QJsonArray resolved;
    QMap<QString,F::Binding> values;
    badRow=-1;
    try {
        for(const auto& v:rows) {
            ++badRow;
            auto row=v.toObject();
            row.remove("originalName");
            auto name=row.value("name").toString();
            const auto formula=migrate(row.value("formula").toString(),false);
            const auto unit=row.value("unit").toString().trimmed();
            if(QRegularExpression("\\b(?:t|time)\\b").match(formula).hasMatch()) failInput("固定参数不能引用时间。");
            const auto spec=m::Unit::parse(unit.toStdString());
            bool numeric=false;
            double val=formula.toDouble(&numeric);
            if(!numeric) {
                auto resolver=[&](const std::string& key) {
                    const auto n=QString::fromStdString(key);
                    if(!values.contains(n)) failInput("请先定义参数 "+n+"，并检查是否互相引用。");
                    return values[n];
                };
                val=F(formula.toStdString(),unit.toStdString(),resolver)(0.);
            }
            if(!std::isfinite(val) || !std::isfinite(spec.scale*val)) failInput("参数值超出范围。");
            row["formula"]=formula;
            row["unit"]=unit;
            row["value"]=val;
            values[name]={unit.toStdString(),[val](double){return val;}};
            resolved.append(row);
        }
        badRow=-1;
        auto updated=doc.root.value("motionData").toObject();
        for(const auto& kind:updated.keys()) {
            if(kind=="globalParameters" || !updated.value(kind).isArray()) continue;
            auto list=updated.value(kind).toArray();
            bool changed=false;
            for(int i=0;i<list.size();++i) {
                auto row=list.at(i).toObject();
                const auto old=row;
                for(const auto& key:row.keys()) {
                    if(!row.value(key).isString() ||
                       (!key.endsWith("Function") && !key.endsWith("Expression",Qt::CaseInsensitive))) continue;
                    row[key]=migrate(row.value(key).toString(),true);
                }
                if(kind=="vectorForces" && row.value("loadType")=="Aerodynamic") {
                    auto aero=row.value("aerodynamics").toObject();
                    const auto scale=aero.value("windScale");
                    if(scale.isString()) {
                        aero["windScale"]=migrate(scale.toString(),true);
                        row["aerodynamics"]=aero;
                    }
                }
                if(kind=="bodyDrives" && row.contains("channels")) {
                    auto channels=row.value("channels").toObject();
                    for(const auto& axis:channels.keys()) {
                        auto ch=channels.value(axis).toObject();
                        if(ch.contains("expression")) ch["expression"]=migrate(ch.value("expression").toString(),true);
                        channels[axis]=ch;
                    }
                    row["channels"]=channels;
                }
                if(row.contains("actionSequence")) {
                    auto actions=row.value("actionSequence").toArray();
                    for(int j=0;j<actions.size();++j) {
                        auto a=actions.at(j).toObject();
                        if(a.contains("condition")) a["condition"]=migrate(a.value("condition").toString(),true);
                        actions[j]=a;
                    }
                    row["actionSequence"]=actions;
                }
                if(row!=old) {list[i]=row;changed=true;}
            }
            if(changed) updated[kind]=list;
        }
        doc.root["motionData"]=updated;
        doc.root["globalParameters"]=resolved;
        return true;
    } catch(const std::exception& ex) {
        error=inputError(ex);
        return false;
    }
}

bool usesPhysicalInput(const QString& expression) {
    static const QRegularExpression re(QStringLiteral(R"(\[|\b(?:S[0-9]+(?:_(?:X|Y|Z|Mag))?|(?:B|M|D|J|CP|BD|SF|SM|VF|TF|TM|SP|TC|ST|CT|TY|HC|HM|HN|HP|EM|EHA|EMA|PS|INV)[0-9]+_\w+|P_\w+|prev)\b|(?:\d|\.)\s*(?:um|μm|µm|mm|cm|m|km|ft|ms|us|s|min|h|deg|rad|rpm|rev|r|kg|g|kN|mN|N|kgf|lbf|Pa|kPa|MPa|GPa|psi|bar|in|Hz|kHz|J|A|mA|uA|V|mV|kV|kW|W|Ohm|kOhm|Ω|F|uF|mF|H|mH|uH|μH|µH|C|L|mL|uL)\b|[°·%])"));
    return re.match(expression).hasMatch();
}

bool measuredCurveExpression(QByteArray csv,const QString& axis,const QString& axisUnit,
                            bool hold,QString& expression,QString& error) {
    expression.clear();
    if(csv.size()>4*1024*1024) {error="曲线文件大于 4 MiB，请减少数据行。";return false;}
    if(csv.startsWith("\xef\xbb\xbf")) csv.remove(0,3);
    const auto lines=QString::fromUtf8(csv).split('\n');
    const auto header=lines.value(0);
    const QChar sep=header.contains('\t')?'\t':header.contains(';')?';':',';
    const auto columns=header.split(sep);
    const auto readUnit=[](const QString& label) {
        static const QRegularExpression re(R"(^[^\[\],;]*\[([^\[\],;]+)\]\s*$)");
        return re.match(label.trimmed()).captured(1).trimmed();
    };
    const auto ux=readUnit(columns.value(0)),uy=readUnit(columns.value(1));
    double ignored=0;
    if(columns.size()!=2 || ux.isEmpty() || uy.isEmpty() || !convertPhysicalValue(1,uy,uy,ignored)) {
        error="首行须有两列并注明有效单位，例如 位移[mm],载荷[N]，无量纲写 [1]。";return false;
    }
    if(!convertPhysicalValue(1,ux,axisUnit,ignored)) {
        error=QString("首列单位 %1 与变量 %2 的单位 %3 不匹配。").arg(ux,axis,axisUnit);return false;
    }
    QStringList terms={axis,"["+ux+"]","["+uy+"]"};
    double last=0;
    int count=0;
    for(int i=1;i<lines.size();++i) {
        if(lines[i].trimmed().isEmpty()) continue;
        const auto cells=lines[i].split(sep);
        bool a=false,b=false;
        const auto x=cells.value(0).toDouble(&a),y=cells.value(1).toDouble(&b);
        if(cells.size()!=2 || !a || !b || !std::isfinite(x) || !std::isfinite(y)) {
            error=QString("第 %1 行必须是两个有限数值。").arg(i+1);return false;
        }
        if(count && x<=last) {error=QString("第 %1 行横坐标重复或逆序。").arg(i+1);return false;}
        if(++count>32768) {error="试验曲线最多支持 32768 行。";return false;}
        terms<<QString::number(x,'g',17)<<QString::number(y,'g',17);
        last=x;
    }
    if(count<2) {error="至少需要两组有效数据。";return false;}
    expression=(hold?"table_hold(":"table_strict(")+terms.join(',')+")";
    error.clear();return true;
}

QString legacyInput(const QString& expression) {
    return usesPhysicalInput(expression)?QString{}:expression;
}

QVector<PhysicalInputVariable> physicalInputVariables(const NativeMotionDocument& doc,bool accepted) {
    QVector<PhysicalInputVariable> out;
    const auto vars=catalog(doc,accepted);
    for(const auto& v:vars) out.push_back(v.info);
    return out;
}

bool checkPhysicalInput(const QString& expression,const QString& unit,const NativeMotionDocument& doc,
                        QString* error, QStringList* used,bool permitFeedback,bool spring) {
    if (used) used->clear();
    if (error) error->clear();
    try {
        compile(expression,unit,catalog(doc),{},nullptr,used,permitFeedback,spring?std::make_shared<SpringState>():nullptr);
        return true;
    } catch(const std::exception& ex) {if(error)*error=inputError(ex); return false;}
}

bool previewPhysicalInput(const QString& expression,const QString& unit,const NativeMotionDocument& doc,
                          const QMap<QString,double>& inputs,double time,double& result,QString& error,
                          bool permitFeedback,bool spring) {
    try {
        result=compile(expression,unit,catalog(doc),{},&inputs,nullptr,permitFeedback,spring?std::make_shared<SpringState>():nullptr)(time);
        error.clear(); return true;
    } catch(const std::exception& ex) {error=inputError(ex);return false;}
}

bool scanPhysicalInput(const QString& expression,const QString& unit,const NativeMotionDocument& doc,
                       const QMap<QString,double>& inputs,double time,const QString& axis,
                       const QVector<double>& points,QVector<double>& results,QString& error,
                       bool permitFeedback,bool spring,bool accepted) {
    results.clear();
    auto values=inputs;
    if(axis!="t") values.insert(axis,0.);
    try {
        auto sampler=compile(expression,unit,catalog(doc,accepted),{},&values,nullptr,permitFeedback,
                             spring?std::make_shared<SpringState>():nullptr,nullptr,{},accepted);
        for(double x:points) {
            if(axis=="t") time=x;
            else values[axis]=x;
            results.append(sampler(time));
        }
        error.clear();
        return true;
    } catch(const std::exception& ex) {
        error=inputError(ex);
        if(results.size()<points.size())
            error=QString("%1 = %2 · %3").arg(axis).arg(points[results.size()],0,'g',10).arg(error);
        results.clear();
        return false;
    }
}

QJsonObject physicalUnitDefinition(const QString& unit) {
    try {
        const auto parsed=m::Unit::parse(unit.toStdString());
        const auto& d=parsed.dim;
        const auto factor=parsed.scale*std::pow(.001,d.length);
        if(!std::isfinite(factor) || factor<=0.) return {};
        return {{"m",d.length},{"kg",d.mass},{"s",d.time},{"A",d.current},{"rad",d.angle},{"factor",factor}};
    } catch(const std::exception&) {return {};}
}

bool convertPhysicalValue(double value,const QString& from,const QString& to,double& result) {
    try {
        result=m::convert(value,m::Unit::parse(from.toStdString()),m::Unit::parse(to.toStdString()));
        return true;
    } catch(const std::exception&) {return false;}
}

bool parsePhysicalValue(const QString& text,const QString& displayUnit,double& result,QString& error) {
    bool ok=false;
    double value=text.trimmed().toDouble(&ok);
    if(ok && std::isfinite(value)) { result=value; error.clear(); return true; }
    try {
        auto src=text.trimmed();
        static const QRegularExpression pair(QStringLiteral(R"(^([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?)\s*([A-Za-z°%µμΩ][A-Za-z0-9°µμΩ%·⋅×*/()^⁻¹²³⁴⁵⁶+−-]*)$)"));
        auto match=pair.match(src);
        if(match.hasMatch()) src=match.captured(1)+"["+match.captured(2)+"]";
        if (QRegularExpression("\\b(?:t|time)\\b").match(src).hasMatch())
            failInput(QStringLiteral("固定参数不能引用时间。"));
        result=F(src.toStdString(),displayUnit.toStdString(),{})(0);
        if(!std::isfinite(result))failInput(QStringLiteral("请输入有限数值。"));
        error.clear();return true;
    } catch(const std::exception& ex) {error=inputError(ex);return false;}
}

NativeMeasureFormula physicalSensorProgram(const NativeMotionDocument& doc,const NativeMeasure& spec,NativeMeasureReader reader) {
    if(spec.expression.isEmpty()) throw std::invalid_argument("请填写测量公式。");
    try {
        auto f=compile(spec.expression,nativeMeasureUnit(spec),catalog(doc,true),{},nullptr,nullptr,true,{},nullptr,
                       std::move(reader),true,{"S"+QString::number(spec.source)});
        return [p=std::move(f)](double t){
            try {return p(t);}
            catch (const std::exception& e) {failInput(inputError(e));}
        };
    } catch(const std::exception& ex) {failInput(inputError(ex));}
}

bool checkAcceptedCondition(const QString& expression,const QString& unit,const NativeMotionDocument& doc,QString* error,QStringList* used) {
    if(used) used->clear();
    try {
        compile(expression,unit,catalog(doc,true),{},nullptr,used,true,{},nullptr,{},true);
        if(error) error->clear();
        return true;
    } catch(const std::exception& ex) {if(error) *error=inputError(ex);return false;}
}

std::function<double(double,double)> acceptedCondition(NativeMotionSystem& system,const NativeMotionDocument& doc,
                                                const QString& expression,const QString& unit) {
    auto frame=std::make_shared<m::View>();
    auto elapsed=std::make_shared<double>(0.);
    auto program=compile(expression,unit,catalog(doc,true),frame,nullptr,nullptr,true,{},nullptr,{},true,{},{},elapsed);
    return [program,frame,elapsed,&system](double t,double tau) {
        *elapsed=std::max(0.,tau);
        *frame=recordedView(system,t);
        try {return program(t);}
        catch (const std::exception& e) {failInput(inputError(e));}
    };
}

std::function<double(double)> liveFeedbackFormula(NativeMotionSystem& system,const QJsonObject& row) {
    const auto& doc=system.sourceInput->document;
    const auto spec=nativeMeasure(row,&doc);
    const auto view=std::make_shared<m::View>(m::live(system.nativeBodies));
    const InputOrigin origin{"sensors",title(row),row.value("id").toInt(-1)};
    auto fn=compile(spec.expression,nativeMeasureUnit(spec),catalog(doc),view,nullptr,nullptr,true,{});
    return [fn,origin](double t){return origin.value(fn,t);};
}

std::shared_ptr<motion::MotionFunction> nativeTrajectoryFunction(const NativeMotionDocument& doc,const QJsonObject& row,
    const QString& axis,const QString& expression,const QString& unit) {
    const InputOrigin origin{axis.isEmpty()?"controlInputs":"bodyDrives",
        axis.isEmpty()?title(row):title(row)+" · "+axis,row.value("id").toInt(-1)};
    try {
        auto fn=compile(expression,unit,catalog(doc),{},nullptr,nullptr,false,{});
        return std::make_shared<InputFunction>(std::move(fn),origin);
    } catch(const std::bad_alloc&) {throw;}
      catch(const std::exception& ex) {
        throw NativeEvaluationError(origin.kind,origin.id,origin.name+" · 规定运动无效。"+inputError(ex));
    }
}

QString nativeCommandUnit(const QString& kind,const QJsonObject& row) {
    if(kind=="powerSupplies") return "V";
    if(kind=="hydraulicNodes") return "MPa";
    if(kind=="hydraulicComponents") {
        const auto type=row.value("componentType").toString();
        return type=="Pump"?"rpm":type=="FlowSource"?"L/min":"";
    }
    if(kind=="hydraulicCylinders" || kind=="hydraulicMotors")
        return row.value("supplyMode")=="FlowCommand"?"L/min":"";
    const auto mode=row.value("controlMode").toString();
    if(mode=="DutyCommand" || mode=="ExternalInverter") return {};
    if(mode=="VoltageCommand") return "V";
    if(mode=="CurrentClosedLoop") return "A";
    if(mode=="PositionClosedLoop") return "°";
    if(mode=="SpeedCommand" || kind=="electricMotors" || kind=="inverters") return "rpm";
    if(kind=="emaActuators" || kind=="ehaActuators") return mode=="VelocityServo"?"mm/s":"mm";
    return {};
}

NativeServoUnits nativeServoUnits(const QString& kind,const QJsonObject& row,const NativeMotionDocument& doc) {
    QString target=kind;
    double initialStrokeMm=row.value("initialStroke").toDouble(150.);
    if(kind=="inverters") {
        const int id=row.value("id").toInt(-1);
        if(id<0) return {};
        target.clear();
        for(const QString& group:QStringList{"electricMotors","emaActuators","ehaActuators"}) {
            for(const auto& item:doc.collection(group)) {
                const auto actuator=item.toObject();
                if(!actuator.value("enabled").toBool(true) || actuator["controlMode"]!="ExternalInverter"
                   || actuator.value("inverterId").toInt(-1)!=id) continue;
                if(!target.isEmpty()) return {};
                target=group;
                initialStrokeMm=actuator.value("initialStroke").toDouble(150.);
            }
        }
    }
    // 电液泵的速度环输出电压。电机和电动缸的速度环输出电流。
    if(target=="ehaActuators") return {"mm","rpm","rpm/mm","V/rpm","V/(rpm·s)",{},initialStrokeMm};
    if(target=="emaActuators") return {"mm","mm/s","1/s","A·s/mm","A/mm","V/A",initialStrokeMm};
    if(target=="electricMotors") return {"°","rpm","rpm/°","A/rpm","A/(rpm·s)","V/A"};
    return {};
}

QString nativeCommandUnit(const QString& kind,const QJsonObject& row,const NativeMotionDocument& doc) {
    if(kind!="inverters") return nativeCommandUnit(kind,row);
    const auto servo=nativeServoUnits(kind,row,doc);
    if(servo.position.isEmpty()) return QStringLiteral("未确定");
    const auto mode=row.value("controlMode").toString("SpeedClosedLoop");
    if(mode=="PositionClosedLoop") return servo.position;
    if(mode=="SpeedClosedLoop") return servo.speed;
    return nativeCommandUnit(kind,row);
}

std::shared_ptr<motion::MotionFunction> nativeCommandFunction(NativeMotionSystem& sys,
    const QString& kind,const QJsonObject& row,const QString& expression) {
    const InputOrigin origin{kind,title(row),row.value("id").toInt(-1)};
    try {
        if(!sys.sourceInput) failInput("缺少本次运行的模型。");
        auto live=std::make_shared<m::View>(m::live(sys.nativeBodies));
        const auto unit=nativeCommandUnit(kind,row,sys.sourceInput->document);
        if(unit=="未确定") failInput("请在一个已启用的执行器中选用该逆变器，避免未关联或重复关联。");
        auto fn=compile(expression,unit.isEmpty()?QStringLiteral("1"):unit,catalog(sys.sourceInput->document),
                        live,nullptr,nullptr,true,{},&sys);
        return std::make_shared<InputFunction>(std::move(fn),origin);
    } catch(const std::bad_alloc&) {throw;}
      catch(const std::exception& ex) {
        throw NativeEvaluationError(kind,origin.id,origin.name+" · 指令函数无效。"+inputError(ex));
    }
}

void installNativePhysicalInputs(NativeMotionSystem& sys,const NativeMotionDocument& doc) {
    std::shared_ptr<m::View> live;
    Catalog vars;
    for(const QString& kind:QStringList{"scalarForces","threePointForces","scalarTorques","threePointTorques",
                                        "vectorForces","springs","drives"}) {
        const bool spring=kind=="springs", drive=kind=="drives", vector=kind=="vectorForces";
        for(const auto& rv:doc.collection(kind)) {
            const auto row=rv.toObject();
            if(!drive && !row.value("enabled").toBool(true)) continue;
            const auto mode=row.value("controlMode").toString("Position");
            const bool torque=kind.endsWith("Torques") || (spring && row.value("springType").toString()=="Torsional")
                || (vector && row.value("loadType").toString()=="Torque") || (drive && mode=="Torque");
            if(vector && (row.value("magnitudeMode").toString("Constant")=="Constant" || row.value("loadType").toString()=="Bushing")) continue;
            const QString expr=row.value(vector || drive ? "expression" : (kind.endsWith("Torques")?"torqueFunction":"forceFunction")).toString().trimmed();
            const auto damp=spring && row.value("dampingEnabled").toBool(true) ? row.value("dampingFunction").toString().trimmed() : QString();
            if(!usesPhysicalInput(expr) && !usesPhysicalInput(damp)) continue;
            try {
                if(!live) {
                    live=std::make_shared<m::View>(m::live(sys.nativeBodies));
                    vars=catalog(doc);
                }
                const int id=row.value("id").toInt();
                const std::string key=std::to_string(id);
                const InputOrigin origin{kind,title(row),id};
                const QString output=torque?"mN*mm":"mN";
                const auto curve=row.value("velocityCurve").toObject();
                if ((spring && MxMotionExt::SpringVelocityCurveLaw::fromJson(curve).hasActiveCurve()) ||
                    (!spring && MxMotionExt::ForceVelocityCurveLaw::fromJson(curve).hasActiveTerm()))
                    failInput(QStringLiteral("测量函数与附加速度/间距载荷不能同时启用，请合并为一条公式。"));
                if(spring) {
                    const auto& def=sys.springs_map.at(key);
                    if(def.has_table) failInput(QStringLiteral("请在表格与测量函数之间选择一种弹簧定义。"));
                    auto fn=std::make_shared<SpringInput>();
                    fn->source=origin;
                    fn->k=def.k; fn->c=def.c_linear;
                    if(!expr.isEmpty()) fn->force=std::make_unique<F>(compile(expr,output,vars,live,nullptr,nullptr,true,fn->state,&sys));
                    if(!damp.isEmpty()) fn->damping=std::make_unique<F>(compile(damp,output,vars,live,nullptr,nullptr,true,fn->state,&sys));
                    bool bound=false;
                    for(const auto& link:sys.Get_linklist()) {
                        if(link->GetNameString()!=key) continue;
                        if(torque) {
                            if(auto rsda=std::dynamic_pointer_cast<motion::MotionLinkRSDA>(link)) {
                                rsda->RegisterTorqueFunctor(fn); bound=true;
                            }
                        } else if(auto tsda=std::dynamic_pointer_cast<motion::MotionLinkTSDA>(link)) {
                            tsda->RegisterForceFunctor(fn); bound=true;
                        }
                    }
                    if(!bound) failInput(QStringLiteral("未找到弹簧求解对象。"));
                } else if(drive) {
                    if(!row.value("driveTableX").toArray().isEmpty() || !row.value("tableX").toArray().isEmpty())
                        failInput(QStringLiteral("时间表与测量公式不能同时控制同一驱动。"));
                    const bool effort=mode=="Force" || mode=="Torque";
                    const bool rotation=row.value("motionType").toString()=="Rotation";
                    QString unit=effort?(torque?"N*mm":"N"):(rotation?"rad":"mm");
                    if(mode=="Velocity") unit+="/s";
                    auto fn=std::make_shared<InputFunction>(compile(expr,unit,vars,live,nullptr,nullptr,effort,{},&sys),origin);
                    for(const auto& ctrl:doc.collection("controllers"))
                        if(ctrl.toObject().value("enabled").toBool(true) && ctrl.toObject().value("targetDriveId").toInt(-1)==id)
                            failInput(QStringLiteral("该驱动已由控制器接管。"));
                    if(effort) sys.effortMotors.at(id)->command=fn;
                    else {
                        bool bound=false;
                        for(const auto& link:sys.Get_linklist())
                            if (link->GetNameString()==key)
                                if(auto motor=std::dynamic_pointer_cast<motion::MotionLinkMotor>(link)) {
                                    motor->SetMotorFunction(fn); bound=true;
                                }
                        if(!bound) failInput(QStringLiteral("未找到运动驱动。"));
                    }
                } else if(vector) {
                    const auto body=sys.nativeBodies.at(row.value("bodyId").toInt(-1));
                    auto fn=std::make_shared<InputFunction>(compile(expr,output,vars,live,nullptr,nullptr,true,{},&sys),origin);
                    bool bound=false;
                    for(const auto& mf:body->GetForceList())
                        if(mf && mf->GetNameString()==key && (mf->GetMode()==motion::MotionForce::TORQUE)==torque) {
                            mf->SetMforce(1); mf->SetModulation(fn); bound=true;
                        }
                    if(!bound) failInput(QStringLiteral("未找到矢量载荷对应的运动体或施力点。"));
                } else {
                    auto fn=std::make_shared<ScalarInput>(compile(expr,output,vars,live,nullptr,nullptr,true,{},&sys),origin);
                    bool bound=false;
                    for(const auto& item:sys.Get_otherphysicslist()) {
                        auto container=std::dynamic_pointer_cast<motion::MotionLoadContainer>(item);
                        if(!container) continue;
                        for(const auto& ld:container->GetLoadList()) {
                            if(!ld || ld->GetNameString()!=key) continue;
                            if(torque) {
                                if(auto t=std::dynamic_pointer_cast<motion::MotionLoadBodyBodyScalarTorque>(ld)) {
                                    t->RegisterTorqueFunctor(fn); bound=true;
                                }
                            } else if(auto f=std::dynamic_pointer_cast<motion::MotionLoadBodyBodyScalarForce>(ld)) {
                                f->RegisterForceFunctor(fn); bound=true;
                            }
                        }
                    }
                    if(!bound) failInput(QStringLiteral("未找到连接载荷求解对象。"));
                }
            } catch(const std::exception& ex) {
                failInput(title(row)+QStringLiteral(" · 函数检查失败，")+inputError(ex));
            }
        }
    }
}
} // namespace MotionOcc
