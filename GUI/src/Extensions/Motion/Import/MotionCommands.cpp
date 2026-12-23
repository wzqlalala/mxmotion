#include "MotionMigration_p.h"
#include <QSet>

namespace MxMotionExt::Migration {
namespace {

// 只将引号与括号以外的 name=value 当作新字段。函数内的比较和路径不能拆散。
QString tokenize(Entry& row)
{
    const auto& line=row.text;
    QChar quote;
    int depth=0;
    QString field;
    int start=0, end=line.size();
    for (int i=0;i<line.size();++i) {
        const auto c=line[i];
        if (!quote.isNull()) {
            if (c==quote) {
                if (i+1<line.size() && line[i+1]==quote) ++i;
                else quote=QChar();
            }
            continue;
        }
        if (c=='\'' || c=='"') {quote=c;continue;}
        if (c=='(' || c=='{' || c=='[') {++depth;continue;}
        if (c==')' || c=='}' || c==']') {--depth;continue;}
        if (depth || !(c.isLetter() || c=='_') || (i && !line[i-1].isSpace())) continue;
        int j=i;
        while (j<line.size() && (line[j].isLetterOrNumber() || line[j]=='_')) ++j;
        int eq=j;
        while (eq<line.size() && line[eq].isSpace()) ++eq;
        if (eq==line.size() || line[eq]!='=' || (eq+1<line.size() && line[eq+1]=='=')) continue;
        if (field.isEmpty()) end=i;
        else putField(row,field,line.mid(start,i-start));
        field=line.mid(i,j-i);
        start=eq+1;
        i=eq;
    }
    if (!field.isEmpty()) putField(row,field,line.mid(start));
    if (depth || !quote.isNull()) row.issue(QStringLiteral("括号或引号未闭合"));
    return line.left(end).simplified().toLower();
}

QString removeComment(const QString& text)
{
    QChar quote;
    int depth=0;
    for (int i=0;i<text.size();++i) {
        const QChar c=text[i];
        // 条件表达式中的 ! 用于取反。行首与普通顶层尾注才作为注释。
        if (quote.isNull() && c=='!' && depth==0) return text.left(i).trimmed();
        if (quote.isNull() && c=='(') ++depth;
        if (quote.isNull() && c==')') depth=qMax(0,depth-1);
        if (c=='"' || c=='\'') {
            if (quote.isNull()) quote=c;
            else if (quote==c) quote=QChar();
        }
    }
    return text.trimmed();
}

struct Command {
    const char* type;
    const char* name;
    const char* variant;
};

const QMap<QString, Command>& patterns()
{
    static const QMap<QString, Command> names{
        {"geometry create shape link",{"GRAPHICS","LINK_NAME","LINK"}},
        {"geometry create shape cylinder",{"GRAPHICS","CYLINDER_NAME","CYLINDER"}},
        {"geometry create shape ellipsoid",{"GRAPHICS","ELLIPSOID_NAME","ELLIPSOID"}},
        {"geometry create shape block",{"GRAPHICS","BLOCK_NAME","BLOCK"}},
        {"part create rigid_body name_and_position",{"PART","PART_NAME",""}},
        {"part create rigid_body mass_properties",{"MASS","PART_NAME",""}},
        {"part create rigid_body initial_velocity",{"VELOCITY","PART_NAME",""}},
        {"part create flexible_body name_and_position",{"FLEX_BODY","FLEXIBLE_BODY_NAME",""}},
        {"part create flexible_body modal_ics",{"FLEX_MODES","FLEXIBLE_BODY_NAME",""}},
        {"marker create",{"MARKER","MARKER_NAME",""}},
        {"material create",{"MATERIAL","MATERIAL_NAME",""}},
        {"variable create",{"DESIGN","VARIABLE_NAME",""}},
        {"part create equation differential_equation",{"DIFF","DIFFERENTIAL_EQUATION_NAME",""}},
        {"data_element create plant input",{"PINPUT","PLANT_INPUT_NAME",""}},
        {"data_element create plant output",{"POUTPUT","PLANT_OUTPUT_NAME",""}},
        {"data_element create spline",{"SPLINE","SPLINE_NAME",""}},
        {"data_element create variable",{"VARIABLE","VARIABLE_NAME",""}},
        {"constraint create motion_generator",{"MOTION","MOTION_NAME",""}},
        {"constraint create motion",{"MOTION","MOTION_NAME",""}},
        {"constraint create complex_joint coupler",{"COUPLER","COUPLER_NAME",""}},
        {"constraint create complex_joint gear",{"GEAR","GEAR_NAME",""}},
        {"force create body gravitational",{"ACCGRAV","GRAVITY_FIELD_NAME",""}},
        {"force create element_like bushing",{"BUSHING","BUSHING_NAME",""}},
        {"force create element_like translational_spring_damper",{"SPRINGDAMPER","SPRING_DAMPER_NAME","TRANSLATIONAL"}},
        {"force create element_like rotational_spring_damper",{"SPRINGDAMPER","SPRING_DAMPER_NAME","ROTATIONAL"}},
        {"force create element_like torsion_spring_damper",{"SPRINGDAMPER","SPRING_DAMPER_NAME","ROTATIONAL"}},
        {"force create direct single_component_force",{"SFORCE","SINGLE_COMPONENT_FORCE_NAME",""}},
        {"force create direct general_force",{"GFORCE","GENERAL_FORCE_NAME",""}},
        {"force create direct force_vector",{"VFORCE","FORCE_VECTOR_NAME",""}},
        {"force create direct torque_vector",{"VTORQUE","TORQUE_VECTOR_NAME",""}},
        {"contact create",{"CONTACT","CONTACT_NAME",""}},
        {"simulation single_run transient",{"SIMULATE","MODEL_NAME","TRANSIENT"}},
        {"simulation single_run dynamics",{"SIMULATE","MODEL_NAME","DYNAMICS"}},
        {"simulation single_run kinematics",{"SIMULATE","MODEL_NAME","KINEMATICS"}},
        {"simulation script create",{"SCRIPT","SIM_SCRIPT_NAME",""}},
        {"measure create point",{"MEASURE","MEASURE_NAME","POINT"}},
        {"measure create object",{"MEASURE","MEASURE_NAME","OBJECT"}},
        {"measure create function",{"MEASURE","MEASURE_NAME","FUNCTION"}},
        {"output_control create request",{"REQUEST","REQUEST_NAME",""}}
    };
    return names;
}

struct Branch {
    bool active=true;
    bool parent=true;
    bool other=false;
    bool known=true;
};

// 仅对当前文件已声明的对象做存在性判断。外部变量、插件状态及任意语句不求值。
bool branch(Entry& row,const QString& verb,const Preview& out,const QMap<QString,int>& objects,
            QVector<Branch>& stack,const QString& model)
{
    const auto enabled=stack.isEmpty() || stack.last().active;
    if (verb=="if") {
        row.type="GUARD";
        Branch item;
        item.parent=enabled;
        item.active=enabled;
        if (enabled) {
            checkFields(row,"CONDITION CON");
            auto expr=row.fields.value("CONDITION",row.fields.value("CON")).trimmed();
            expr.remove(QRegularExpression("\\s+"));
            static const QRegularExpression exists(
                R"REGEX(^\((!?)(\()?DB_EXISTS\(["'](\.[\p{L}\d_.]+)["']\)(\))?\)$)REGEX",
                QRegularExpression::CaseInsensitiveOption);
            const auto match=exists.match(expr);
            auto key=normalized(match.captured(3));
            const bool local=key.count('.')==1 || key.startsWith(".colors.") ||
                (!model.isEmpty() && key.startsWith(normalized(model)+"."));
            if (!match.hasMatch() || match.captured(2).isEmpty()!=match.captured(4).isEmpty() || !local) {
                item.known=false;
                row.issue(QStringLiteral("此条件依赖外部变量或运行环境，请提供选定分支的展开文件"));
            } else {
                row.key=key;
                bool found=out.availableModels.contains(key,Qt::CaseInsensitive) || key==normalized(model)+".ground" ||
                           objects.contains("EXISTS|"+key);
                item.active=found!=(!match.captured(1).isEmpty());
                row.notes << (item.active?QStringLiteral("在空模型中条件成立，检查本分支"):
                                          QStringLiteral("在空模型中条件不成立，跳过本分支"));
            }
        }
        stack.append(item);
        return true;
    }
    if (verb=="else" || verb=="end") {
        row.type="GUARD";
        if (stack.isEmpty() || !row.fields.isEmpty()) row.issue(QStringLiteral("条件段结构不完整"));
        else if (verb=="end") stack.removeLast();
        else {
            auto& item=stack.last();
            if (item.other) row.issue(QStringLiteral("条件段重复出现备用分支"));
            item.other=true;
            item.active=item.parent && (!item.known || !item.active);
        }
        return true;
    }
    if (!enabled) {
        row.type="SKIPPED";
        row.notes << QStringLiteral("该命令不在选定分支中");
        return true;
    }
    return false;
}

bool activity(Entry& row,const QString& verb,const QString& model,Preview& out,const QMap<QString,int>& objects)
{
    const auto& v=row.fields;
    if (!verb.endsWith(" attributes") && !verb.endsWith(" att")) return false;
    if (!v.contains("ACTIVE") && !v.contains("ACT") && !v.contains("DEPENDENCY") && !v.contains("DEP")) return false;
    auto option=[&](const QString& longKey,const QString& shortKey){return unquote(v.value(longKey,v.value(shortKey))).toLower();};
    row.type="UPDATE";
    const auto on=option("ACTIVE","ACT");
    const auto dependency=option("DEPENDENCY","DEP");
    if (!QStringList{"on","off","yes","no","true","false"}.contains(on) ||
        (!dependency.isEmpty() && !QStringList{"off","false","no"}.contains(dependency))) {
        row.issue(QStringLiteral("需核对启停条件及其依赖对象"));return true;
    }
    const bool suppress=on=="off" || on=="false" || on=="no";
    QStringList kinds;
    if (verb.startsWith("constraint ")) kinds=QStringList{"JOINT","MOTION","COUPLER","GEAR"};
    else if (verb.startsWith("force ")) kinds=QStringList{"SFORCE","VFORCE","VTORQUE","GFORCE","BUSHING","SPRINGDAMPER"};
    else if (verb.startsWith("contact ")) kinds=QStringList{"CONTACT"};
    QString name;
    for (auto it=v.cbegin();it!=v.cend();++it)
        if (it.key().endsWith("_NAME") || it.key().endsWith("_N")) {
            if (!name.isEmpty()) {row.issue(QStringLiteral("一次只能更改一个对象的启停状态"));return true;}
            name=normalized(modelPath(it.value(),model));
        }
    row.key=name;
    int match=-1;
    for (const auto& kind:kinds) {
        const auto id=objects.value(kind+"|"+name,-1);
        if (id<0) continue;
        if (match>=0) {row.issue(QStringLiteral("同名对象的启停关系不明确"));return true;}
        match=id;
    }
    if (match<0) row.issue(QStringLiteral("找不到需要切换状态的约束或载荷"));
    else {
        out.records[match].suppressed=suppress;
        row.notes << (suppress?QStringLiteral("源端已停用该对象，未加入求解"):QStringLiteral("源端恢复启用该对象"));
    }
    return true;
}

void categorize(Entry& row, const QString& verb, QString& model, QString& frame,
                Preview& out, QMap<QString,int>& objects)
{
    auto& v=row.fields;
    row.owner=model;
    row.context=frame;
    if (activity(row,verb,model,out,objects)) return;
    if (verb=="plugin load" && normalized(v.value("PLUGIN_NAME"))==".mdi.plugins.amachinery") {
        row.type="DEPENDENCY";
        row.key=v.value("PLUGIN_NAME");
        checkFields(row,"PLUGIN_NAME");
        row.notes<<QStringLiteral("记录机械模块依赖，仅解析模型数据，不加载外部插件");
        return;
    }
    if (verb=="part modify flexible_body deformed_mode_display" || verb=="part modify flexible_body visual_representation") {
        row.type="STYLE";
        row.key=modelPath(v.value("FLEXIBLE_BODY_NAME"),model);
        checkFields(row,"FLEXIBLE_BODY_NAME DEFORMED_MODE_NUMBER DISPLAY_ONLY_DEFORMED SCALE_FACTOR COMMENTS");
        row.notes << QStringLiteral("显示比例或变形阶次按本地设置显示，不会缩放实际位移");
        return;
    }
    if (verb=="floating_marker create") {
        row.type="FLOATING";
        row.key=modelPath(v.value("FLOATING_MARKER_NAME"),frame);
        checkFields(row,"FLOATING_MARKER_NAME ADAMS_ID");
        return;
    }
    if (verb=="executive_control set numerical_integration_parameters" ||
        verb=="executive_control set equilibrium_parameters" ||
        verb=="executive_control set initial_conditions_parameters") {
        row.type="INTEGRATOR";
        row.variant=verb.section(' ',-1);
        return;
    }
    if (verb=="ude create instance" || verb=="ude modify instance") {
        row.key=modelPath(v.value("INSTANCE_NAME"),model);
        if (verb=="ude create instance") {
            static const QMap<QString,QString> known{
                {"cable_sys","CAB_SYSTEM"},{"cable_anchor","CAB_ANCHOR"},{"cable_pulley","CAB_PULLEY"},
                {"cable_pulley_props","CAB_PROFILE"},{"cable_cable","CAB_ROUTE"}};
            const auto definition=normalized(v.value("DEFINITION_NAME"));
            const auto target=known.value(definition.section('.',-1));
            row.type="INSTANCE";
            if (definition.section('.',0,-2)!=".amachinery.udes" || target.isEmpty()) {
                row.issue(QStringLiteral("组件没有已验证的本地定义，请同时提供展开模型"));return;
            }
            checkFields(row,"INSTANCE_NAME DEFINITION_NAME LOCATION ORIENTATION");
            for (const auto* attr:{"LOCATION","ORIENTATION"}) {
                if (!v.contains(attr) || target=="CAB_PULLEY") continue;
                const auto xyz=splitList(v.value(attr));
                if (xyz.size()!=3) row.issue(QStringLiteral("组件位姿缺少分量"));
                for (const auto& x:xyz) {
                    double n=0;
                    if (!number(x,n,1) || std::abs(n)>1.e-12) row.issue(QStringLiteral("组件坐标有附加变换，请核对安装位置"));
                }
            }
            const auto id="CABLE_INSTANCE|"+normalized(row.key);
            if (objects.contains(id)) {row.issue(QStringLiteral("同名线缆组件重复创建"));return;}
            objects[id]=out.records.size();
            row.type=target;
            row.variant="PACKAGED";
            row.fields.clear();
            row.fields["INS"]=row.key;
            if (target=="CAB_PULLEY") {
                if (v.contains("LOCATION")) row.fields["INSTANCE_LOCATION"]=v.value("LOCATION");
                if (v.contains("ORIENTATION")) row.fields["INSTANCE_ORIENTATION"]=v.value("ORIENTATION");
            }
            row.notes<<QStringLiteral("参数取自同一实例下的属性定义");
        } else {
            row.type="UPDATE";
            checkFields(row,"INSTANCE_NAME");
            const auto local=normalized(row.key);
            const auto direct=objects.value("CABLE_INSTANCE|"+local,-1);
            const auto simple=normalized(modelPath(local.section('.',-1),model));
            const auto linked=objects.value("CABLE_INSTANCE|"+simple,-1);
            if (direct<0 && (linked<0 || normalized(out.records[linked].fields.value("SYS"))!=local.section('.',0,-2)))
                row.issue(QStringLiteral("没有找到实例或其所属系统"));
            else row.notes<<QStringLiteral("实例属性按文件中的设置顺序合并");
        }
        return;
    }
    if (verb=="variable modify") {
        const auto key=modelPath(v.value("VARIABLE_NAME"),model);
        const int found=objects.value("CABLE_INSTANCE|"+normalized(key.section('.',0,-2)),-1);
        if (found>=0) {
            row.type="INSTANCE_VALUE";
            row.key=key;
            checkFields(row,"VARIABLE_NAME STRING_VALUE REAL_VALUE INTEGER_VALUE OBJECT_VALUE");
            auto& parent=out.records[found];
            QString value;
            for (const auto* attr:{"STRING_VALUE","REAL_VALUE","INTEGER_VALUE","OBJECT_VALUE"}) {
                if (!v.contains(attr)) continue;
                if (!value.isEmpty()) row.issue(QStringLiteral("组件参数值重复"));
                value=unquote(v.value(attr));
            }
            static const QMap<QString,QString> names{
                {"SYSTEM","SYS"},{"REF_MARKER","REF"},{"LENGTH","LEN"},{"TRACK","TRA"},{"PROPERTIES","PRO"},
                {"DEPTH","DEP"},{"WIDTH","WID"},{"RADIUS","RAD"},{"ANGLE","ANG"},{"AXIS_ROTATION","AXI_ROT"},
                {"DIAMETER","DIA"},{"DENSITY","DEN"},{"MASS","MAS"},{"INERTIA","INE"},{"YOUNG","YOU"},
                {"DAMPING","DAM"},{"VELOCITY","VEL"},{"SOLVER","SOL"},{"GRAVITY","GRA"},{"DISENGAGEMENT","DIS"},
                {"MESH","MES"},{"ZONE","ZON"},{"DELTA","DEL"},{"PULLEY_RESULTS","PUL"},{"SPAN_RESULTS","SPA"}};
            const auto name=key.section('.',-1).toUpper();
            const auto prop=names.value(name,name);
            if (prop=="INS" || prop.isEmpty() || value.isEmpty()) row.issue(QStringLiteral("未识别组件属性值"));
            else {
                if (parent.fields.contains(prop)) row.notes << QStringLiteral("按文件顺序取最后一次赋值");
                parent.fields[prop]=value;
                row.dependsOn<<parent.key;
                row.notes << QStringLiteral("已归入所属线缆组件");
            }
            return;
        }
    }
    if (classifyCable(row,verb)) return;
    if (verb=="model create") {
        model=modelPath(v.value("MODEL_NAME",v.value("MODEL")),{});
        if (model.size()<2 || out.availableModels.contains(model,Qt::CaseInsensitive))
            row.issue(QStringLiteral("模型名为空或重复"));
        else out.availableModels << model;
        row.owner=row.key=model;
        row.type="MODEL";
        frame=model+".ground";
        checkFields(row,"MODEL MODEL_NAME TITLE COMMENTS FIT_TO_VIEW");
        return;
    }
    if (verb=="defaults units") {row.type="UNITS"; return;}
    if (verb=="defaults coordinate_system" || verb=="defaults model") {
        row.type="DEFAULTS";
        if (v.contains("DEFAULT_COORDINATE_SYSTEM"))
            frame=modelPath(v["DEFAULT_COORDINATE_SYSTEM"],model);
        if (v.contains("MODEL_NAME") && modelPath(v["MODEL_NAME"],{}).compare(model,Qt::CaseInsensitive)!=0)
            row.issue(QStringLiteral("默认模型切换需核对对象作用域"));
        checkFields(row,"DEFAULT_COORDINATE_SYSTEM MODEL_NAME PART_NAME");
        return;
    }
    if (verb=="simulation single_run scripted") {
        row.type="SIMULATE";
        checkFields(row,"MODEL_NAME SIM_SCRIPT_NAME");
        const auto name=normalized(modelPath(v.value("SIM_SCRIPT_NAME"),model));
        const auto index=objects.value("SCRIPT|"+name,-1);
        if (index<0 || normalized(modelPath(v.value("MODEL_NAME",model),{}))!=normalized(model)) {
            row.issue(QStringLiteral("未找到当前模型的分析定义"));
            return;
        }
        auto& definition=out.records[index];
        row.key=definition.key;
        row.variant="TRANSIENT";
        row.fields=definition.fields;
        for (const auto* key:{"SIM_SCRIPT_NAME","COMMENTS","ADAMS_ID"}) row.fields.remove(key);
        definition.notes << QStringLiteral("分析设置已用于关联工况");
        definition.bind("scenarios",0);
        return;
    }
    if (verb=="output_control set output" || verb=="output_control set results") {
        row.type="OUTPUT";return;
    }
    if (verb=="default command" || verb=="interface grid undisplay" ||
        verb=="view manage delete" || verb=="display vis model") {
        row.type="STYLE";
        checkFields(row,verb=="default command"?"ECHO":verb=="display vis model"?"MODEL NAME_VIS":
            verb=="view manage delete"?"VIEW":"");
        row.notes<<QStringLiteral("保留源端视图或回显设置，目标工程采用本地显示方式");
        return;
    }
    if (verb=="view zoom" || verb=="view manage orient" || verb=="view manage modify" ||
        verb=="interface dialog undisplay" || verb=="color create" || verb=="color modify" ||
        verb=="view erase" || verb=="view fit" || verb=="model display" || verb=="part display" ||
        verb=="defaults graphics" || verb=="defaults attributes" || verb=="defaults command" ||
        verb.endsWith(" attributes") || verb=="undo begin_block" || verb=="undo end_block" ||
        verb=="geometry modify shape force" || verb=="geometry create shape force" || verb=="geometry create shape spring_damper" ||
        verb=="geometry create shape joint") {
        row.type="STYLE";
        row.notes << QStringLiteral("保留源端显示或编辑设置，采用本地显示方式");
        return;
    }
    if (verb.startsWith("constraint create joint ") || verb.startsWith("constraint create primitive_joint ")) {
        row.type="JOINT";
        row.variant=verb.section(' ',-1).toUpper();
        row.key=modelPath(v.value("JOINT_NAME",v.value("JPRIM_NAME")),model);
    } else if (verb.startsWith("geometry create shape ")) {
        row.type="GRAPHICS";
        row.variant=verb.section(' ',-1).toUpper();
        row.key=modelPath(v.value(row.variant+"_NAME",v.value("GEOMETRY_NAME")),frame);
    } else if (verb.startsWith("file ") || isControlCommand(verb)) {
        row.type="EXTERNAL";
        row.issue(QStringLiteral("文件调用、脚本或外部程序未执行，请提供展开后的模型"));
        return;
    } else {
        const bool modify=verb.contains(" modify ") || verb.endsWith(" modify");
        const auto it=patterns().constFind(QString(verb).replace(" modify"," create"));
        if (it==patterns().cend()) {
            row.type=verb.left(100).toUpper();
            row.issue(QStringLiteral("该建模操作尚不能还原，请检查下游对象"));
            return;
        }
        row.type=it->type;
        row.variant=it->variant;
        row.key=modelPath(v.value(it->name),row.type=="MARKER"?frame:model);
        const QString identity=row.type+"|"+normalized(row.key);
        if (modify && row.type=="PART" && normalized(row.key)==normalized(model)+".ground") {
            checkFields(row,"PART_NAME ADAMS_ID COMMENTS");
            row.type="UPDATE";
            row.notes << QStringLiteral("固定参考体的名称与说明独立保留");
            return;
        }
        // 模态文件读入后自动生成界面节点，导出命令经常只列出对这些标记点的修改。
        const bool generatedNode=row.type=="MARKER" && v.contains("NODE_ID") &&
            objects.contains("FLEX_BODY|"+normalized(row.key.section('.',0,-2)));
        if (modify && !((row.type=="VELOCITY" || generatedNode) && !objects.contains(identity))) {
            if (!objects.contains(identity)) {
                row.issue(QStringLiteral("修改对象不存在或未创建"));
                return;
            }
            auto& target=out.records[objects[identity]];
            if (target.context!=row.context && !v.contains("RELATIVE_TO") && (v.contains("LOCATION") || v.contains("ORIENTATION"))) {
                row.issue(QStringLiteral("修改使用了不同的参考系，需复核位姿"));
                return;
            }
            for (auto a=v.constBegin();a!=v.constEnd();++a) target.fields[a.key()]=a.value();
            row.type="UPDATE";
            row.notes << QStringLiteral("按命令顺序更新源对象");
            return;
        }
    }
    if (row.type=="SIMULATE" || row.type=="ACCGRAV") return;
    if (row.key.isEmpty()) {
        row.issue(QStringLiteral("缺少对象名称"));
        return;
    }
    const QString identity=row.type+"|"+normalized(row.key);
    if (objects.contains(identity)) row.issue(QStringLiteral("同名对象重复创建，请检查来源"));
    else objects[identity]=out.records.size();
}
} // namespace

bool isControlCommand(const QString& text)
{
    static const QSet<QString> external{"system","shell","python","macro","command","plugin","library",
        "call","if","else","for","while","loop","include","batch","quit","exit","start","powershell","cmd"};
    return external.contains(text.section(' ',0,0).toLower());
}

void parseCommands(Preview& out, int file, const QStringList& lines, const Options& options)
{
    QString model,frame;
    QMap<QString,int> objects;
    // 只读展开明确的本地建模文件引用，不解释脚本、系统调用或包含表达式的路径。
    qint64 bytes=QFileInfo(out.inputs[file].path).size();
    std::function<void(int,const QStringList&,int)> scan=[&](int file,const QStringList& lines,int depth) {
    Entry row;
    QVector<Branch> conditions;
    for (int line=0;line<lines.size();++line) {
        QString s=removeComment(lines[line]);
        if (s.isEmpty()) continue;
        if (row.text.isEmpty()) {row.file=file;row.line=line+1;}
        bool more=s.endsWith('&');
        if (more) s.chop(1);
        row.endLine=line+1;
        if (!row.text.isEmpty()) row.text+=' ';
        row.text+=s.trimmed();
        if (row.text.size()>maxRecordBytes || out.records.size()>=maxRecords) {
            out.errors << QStringLiteral("命令过多或单条命令过长，请分模型导出");
            return;
        }
        if (more) continue;
        auto verb=tokenize(row);
            if (verb=="data cre var" || verb=="data_element create variable" ||
                verb=="data mod var" || verb=="data_element modify variable") {
                if (verb=="data cre var") verb="data_element create variable";
                if (verb=="data mod var") verb="data_element modify variable";
                if (row.fields.contains("VAR") && !row.fields.contains("VARIABLE_NAME"))
                    row.fields["VARIABLE_NAME"]=row.fields.take("VAR");
                if (row.fields.contains("FUN") && !row.fields.contains("FUNCTION"))
                    row.fields["FUNCTION"]=row.fields.take("FUN");
            }
        row.originalFields=row.fields;
        for (auto it=row.fields.begin();it!=row.fields.end();++it) {
            if (it.key()!="FUNCTION" && !it.key().endsWith("_FUNCTION") && !(it.key().size()==2 && it.key()[0]=='F' && it.key()[1].isDigit())) continue;
            const auto parts=splitList(it.value());
            if (parts.size()<2) continue;
            QString joined;
            bool quoted=true;
            for (const auto& s:parts) {
                if (s.size()<2 || s.front()!=s.back() || (s.front()!='"' && s.front()!='\'')) {quoted=false;break;}
                joined+=s.mid(1,s.size()-2);
            }
            if (quoted) it.value()=joined;
        }
        if (branch(row,verb,out,objects,conditions,model)) {
            out.records.append(row);
            row=Entry{};
            continue;
        }
        if (verb=="file parasolid read" || verb=="file step read" || verb=="file iges read") {
            row.type="CAD_RESOURCE";
            row.owner=model;
            const auto name=unquote(row.fields.value("FILE_NAME"));
            row.key=QFileInfo(QDir::fromNativeSeparators(name)).fileName();
            QString resolved,why;
            InputFile fileInfo;
            const auto ext=QFileInfo(name).suffix().toLower();
            if (!QStringList{"x_t","xmt_txt","x_b","stp","step","igs","iges"}.contains(ext))
                row.issue(QStringLiteral("几何格式无法确定，请选择对应零件文件"));
            else if (!safeReference(out.inputs.at(file).path,options.resourceRoot,name,resolved,why))
                row.issue(why);
            else if (out.inputs.size()>=64 || QFileInfo(resolved).size()>1024LL*1024*1024)
                row.issue(QStringLiteral("几何附件超出检查限额"));
            else if (!fingerprint(resolved,fileInfo,why)) row.issue(why);
            else {
                out.inputs << fileInfo;
                row.notes << QStringLiteral("已找到原始几何附件");
            }
            out.records.append(row);
            row=Entry{};
            continue;
        }
        if (verb=="file command read" || verb=="file com rea") {
            row.type="SOURCE_COMMANDS";
            checkFields(row,"FILE_NAME FILE FIL");
            auto ref=unquote(row.fields.value("FILE_NAME",row.fields.value("FILE",row.fields.value("FIL"))));
            if (!ref.isEmpty() && QFileInfo(ref).suffix().isEmpty()) ref+=".cmd";
            QString resolved,why;
            if (!ref.endsWith(".cmd",Qt::CaseInsensitive) || ref.contains('(') || ref.contains(')'))
                row.issue(QStringLiteral("只接受明确的本地建模命令文件名"));
            else if (!safeReference(out.inputs.at(file).path,options.resourceRoot,ref,resolved,why)) row.issue(why);
            else if (depth>=8 || out.inputs.size()>=64 || (bytes+=QFileInfo(resolved).size())>maxBytes)
                row.issue(QStringLiteral("引用层级、文件数量或累计大小超过检查上限"));
            else {
                for (const auto& seen:out.inputs) if (QFileInfo(resolved)==QFileInfo(seen.path)) {
                    row.issue(QStringLiteral("引用形成循环或重复加载同一文件"));
                    break;
                }
            }
            row.key=QFileInfo(ref).fileName();
            if (row.level!=Level::Blocked) row.notes<<QStringLiteral("仅检查本地模型声明");
            out.records.append(row);
            if (row.level!=Level::Blocked) {
                QStringList child;
                if (readText(resolved,out,child)) scan(out.inputs.size()-1,child,depth+1);
            }
            row=Entry{};
            continue;
        }
        categorize(row,verb,model,frame,out,objects);
        if (!row.key.isEmpty() && row.level!=Level::Blocked)
            objects["EXISTS|"+normalized(modelPath(row.key,model))]=out.records.size();
        out.records.append(row);
        row=Entry{};
    }
    if (!conditions.isEmpty()) out.errors << QStringLiteral("文件中的条件分支未结束");
    if (!row.text.isEmpty()) {
        row.type="INCOMPLETE";
        row.issue(QStringLiteral("续行未结束，文件可能被截断"));
        out.records << row;
    }
    };
    scan(file,lines,0);
    indexCableRoutes(out);
    if (out.availableModels.isEmpty()) {
        out.errors << QStringLiteral("未找到建模命令。系统批处理与独立脚本不会运行");
        return;
    }
    if (!options.model.isEmpty()) {
        out.model=modelPath(options.model,{});
        if (!out.availableModels.contains(out.model,Qt::CaseInsensitive))
            out.errors << QStringLiteral("源模型列表已改变，请重新选择");
    } else if (out.availableModels.size()==1) out.model=out.availableModels.first();
    else out.errors << QStringLiteral("文件含多个模型，请先选择要导入的模型");
}
} // namespace MxMotionExt::Migration
