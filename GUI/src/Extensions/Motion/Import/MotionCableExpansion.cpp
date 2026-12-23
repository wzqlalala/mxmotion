#include "MotionMapping_p.h"
#include "MotionSheave.h"
#include <QSet>
#include <array>
#include <algorithm>

// 本地辅助展开只生成一套已识别的几何及物性。任何命令文本、宏、文件或用户例程都不传入子进程。
namespace MxMotionExt::Migration {
namespace {
using Fields=QMap<QString,QString>;
struct Declined {QString why;};
void require(bool ok,const QString& why=QStringLiteral("绳路包含尚未核对的参数，请改选展开后的求解模型"))
{
    if (!ok) throw Declined{why};
}
QString one(const Entry& e,const QString& keys)
{
    QString value;
    for (const auto& k:keys.split(' ')) if (e.fields.contains(k)) {
        require(value.isEmpty() && !e.fields[k].trimmed().isEmpty());
        value=e.fields[k].trimmed();
    }
    require(!value.isEmpty(),QStringLiteral("绳路缺少必要参数，请检查组件名称、几何和材料"));
    return value;
}
void allow(const Entry& e,const QString& keys)
{
    const auto valid=keys.split(' ');
    for (auto it=e.fields.cbegin();it!=e.fields.cend();++it)
        require(valid.contains(it.key()),QStringLiteral("绳路含有未确认的附加参数，请先导出求解模型"));
}
QString simple(const QString& name)
{
    // 仅有标识符、规范数字和程序内常量可以参与生成。不得拼接任意属性或文件名。
    static const QRegularExpression id(R"(\A[A-Za-z_][A-Za-z_0-9]{0,62}\z)");
    require(id.match(name).hasMatch(),QStringLiteral("展开时需要明确的组件名，请在源程序中导出求解模型"));
    return name;
}
double numeric(QString value,bool degree=false)
{
    if (degree && value.endsWith('d',Qt::CaseInsensitive)) value.chop(1);
    bool valid=false;
    const double result=value.toDouble(&valid);
    require(valid && std::isfinite(result),QStringLiteral("位置和物性需为有限的常量"));
    return result;
}
QString scalarText(double v)
{
    require(std::isfinite(v));
    return QString::number(v,'g',17);
}
using Triple=std::array<double,3>;
Triple triple(const QString& text,bool degree=false)
{
    const auto fields=splitList(text);
    require(fields.size()==3);
    return {numeric(fields[0],degree),numeric(fields[1],degree),numeric(fields[2],degree)};
}
QString three(const Triple& v,bool degrees=false)
{
    QStringList result;
    for (double d:v) result<<scalarText(d)+(degrees?"d":"");
    return result.join(',');
}
bool near(double a,double b)
{
    return std::abs(a-b)<=1.e-9*std::max({1.,std::abs(a),std::abs(b)});
}
struct Plan {
    explicit Plan(const Preview& p):input(p) {}
    const Preview& input;
    QString model,root,system,path,wheel,profile,first,last,body,cm;
    QMap<QString,const Entry*> items;
    QMap<QString,QVector<const Entry*>> groups;
    QStringList lines;
    QJsonObject properties;
    const Entry& unique(const QString& kind) const
    {
        const auto list=groups.value(kind);
        require(list.size()==1,QStringLiteral("目前可展开一条两端锚固、一个动滑轮的独立离散绳路"));
        return *list.first();
    }
    QString id(QString key) const
    {
        if (key.startsWith(root)) key.remove(0,root.size());
        return simple(key);
    }
    QString marker(QString key) const
    {
        if (key.startsWith(root)) key.remove(0,root.size());
        const auto name=key.split('.');
        require(name.size()==2);
        return simple(name.first())+"."+simple(name.last());
    }
    void collect()
    {
        require(input.format=="CMD" && !input.assisted && !input.reviewOnly && input.errors.isEmpty() &&
                input.inputs.size()==1 && input.cableRoutes.size()==1 && input.availableModels.size()<=1);
        model=simple(input.model);
        root="."+model+".";
        const QSet<QString> kinds{"UNITS","MODEL","DEFAULTS","STYLE","DEPENDENCY","MARKER","PART","MASS",
            "CAB_SYSTEM","CAB_CREATE","CAB_PROFILE","CAB_PULLEY","CAB_ANCHOR","CAB_ROUTE",
            "INSTANCE_VALUE","UPDATE","INTEGRATOR"};
        for (const auto& e:input.records) {
            require(kinds.contains(e.type) && !e.suppressed && e.flags.isEmpty() && (e.unmapped.isEmpty() || e.type=="INTEGRATOR") &&
                    (e.level!=Level::Blocked || (e.type.startsWith("CAB_") && e.type!="CAB_CREATE")),
                    "存在附加指令或未解决的模型问题，请单独导出求解模型");
            groups[e.type].append(&e);
            if (e.type.startsWith("CAB_") && e.type!="CAB_CREATE") {
                const auto name=id(e.key);
                require(!items.contains(name.toLower()));
                items.insert(name.toLower(),&e);
            }
        }
        require(unique("MODEL").key=="."+model && items.size()==6 && groups["CAB_ANCHOR"].size()==2);
        require(one(unique("DEPENDENCY"),"PLUGIN_NAME").toLower()==".mdi.plugins.amachinery");
        Fields units;
        for (auto* e:groups["UNITS"])
            for (auto it=e->fields.cbegin();it!=e->fields.cend();++it) {
                require(!units.contains(it.key()));
                units[it.key()]=it.value().trimmed().toLower();
            }
        const Fields expected{{"LENGTH","mm"},{"ANGLE","deg"},{"TIME","sec"},{"MASS","kg"},{"FORCE","newton"},
                              {"COORDINATE_SYSTEM_TYPE","cartesian"},{"ORIENTATION_TYPE","body313"}};
        require(units==expected,"请保留毫米、度、秒、千克、牛顿及随体 313 坐标定义");
        const auto& sys=unique("CAB_SYSTEM");
        allow(sys,"INS INSTANCE USE COMPONENTS ORIGIN");
        system=id(sys.key);
        const auto& r=unique("CAB_ROUTE");
        path=id(r.key);
        wheel=id(unique("CAB_PULLEY").key);
        profile=id(unique("CAB_PROFILE").key);
        first=id(one(r,"BEG BEGIN"));
        last=id(one(r,"END"));
        require(first!=last && id(one(r,"TRA THROUGH"))==wheel && items.contains(first.toLower()) &&
                items.contains(last.toLower()) && items[first.toLower()]->type=="CAB_ANCHOR" &&
                items[last.toLower()]->type=="CAB_ANCHOR");
        for (const auto* e:items) {
            require(id(one(*e,"INS INSTANCE"))==id(e->key));
            if (e!=&sys) require(id(one(*e,"SYS SYSTEM"))==system);
        }
        const QSet<QString> members{path,first,last,wheel,profile};
        QSet<QString> declared;
        if (sys.fields.contains("COMPONENTS")) {
            require(groups["CAB_CREATE"].isEmpty());
            const auto entries=splitList(one(sys,"COMPONENTS"));
            for (const auto& entry:entries) declared.insert(id(entry));
            require(entries.size()==members.size());
        } else {
            require(one(sys,"USE").toLower()=="create" && groups["CAB_CREATE"].size()==members.size());
            for (const auto* e:groups["CAB_CREATE"]) {
                allow(*e,"INS INSTANCE USE");
                require(one(*e,"USE").toLower()=="create" && id(e->key)==id(one(*e,"INS INSTANCE")));
                declared.insert(id(e->key));
            }
        }
        require(declared==members,"请核对线缆系统的组件与穿绕顺序");
        lines<<"defaults units length=mm angle=deg force=newton mass=kg time=sec"
             <<"defaults units coordinate_system_type=cartesian orientation_type=body313"
             <<"plugin load plugin_name=.MDI.plugins.amachinery"<<"model create model_name="+model;
    }
    void structure()
    {
        const auto& p=unique("PART");
        const auto& m=unique("MASS");
        allow(p,"PART_NAME LOCATION ORIENTATION ADAMS_ID");
        allow(m,"PART_NAME MASS IXX IYY IZZ IXY IYZ IZX CENTER_OF_MASS_MARKER");
        body=id(p.key);
        require(one(p,"PART_NAME")==root+body && p.context==root+"ground" && m.key==p.key &&
                one(m,"PART_NAME")==root+body && body.toLower()!="ground" && !items.contains(body.toLower()));
        cm=marker(one(m,"CENTER_OF_MASS_MARKER"));
        const auto& pulley=unique("CAB_PULLEY");
        require(cm.startsWith(body+".") && marker(one(pulley,"REF"))==cm);
        const auto& sys=unique("CAB_SYSTEM");
        if (sys.fields.contains("ORIGIN")) require(marker(one(sys,"ORIGIN"))==cm);
        const auto begin=marker(one(*items[first.toLower()],"REF"));
        const auto end=marker(one(*items[last.toLower()],"REF"));
        require(begin.startsWith("ground.") && end.startsWith("ground.") && begin!=end);
        QMap<QString,const Entry*> marks;
        const QString origin="ground._"+system+"_origin_";
        const auto originMatches=[&](const Entry& e) {
            const auto zero=[&](const QString& key,const QString& call) {
                auto text=one(e,key);
                text.remove(' ');
                return text=="("+call+"_RELATIVE_TO({0,0,0},"+root+"ground))";
            };
            return e.key==root+origin && zero("LOCATION","LOC") && zero("ORIENTATION","ORI");
        };
        for (const auto* e:groups["MARKER"]) {
            allow(*e,"ADAMS_ID MARKER_NAME LOCATION ORIENTATION");
            const auto key=marker(e->key);
            require(!marks.contains(key) && e->context==root+key.section('.',0,0) && one(*e,"MARKER_NAME")==e->key);
            marks[key]=e;
            if (key==origin) require(originMatches(*e));
            else require((key==begin || key==end || key==cm) && e->level==Level::Imported);
        }
        for (const auto* e:groups["UPDATE"]) {
            if (e->fields.contains("INSTANCE_NAME")) {
                allow(*e,"INSTANCE_NAME");
                const auto name=one(*e,"INSTANCE_NAME");
                require(name.startsWith(root) && items.contains(name.section('.',-1).toLower()) &&
                        (name==root+name.section('.',-1) || name==root+system+"."+name.section('.',-1)));
            } else {
                allow(*e,"MARKER_NAME LOCATION ORIENTATION");
                require(originMatches(*e) && marks.contains(origin));
            }
        }
        for (const auto* e:groups["INSTANCE_VALUE"])
            require(e->level!=Level::Blocked && e->key.startsWith(root) && items.contains(e->key.mid(root.size()).section('.',0,0).toLower()));
        const auto emitMarker=[&](const QString& key) {
            require(marks.contains(key));
            const auto& e=*marks[key];
            const auto loc=triple(one(e,"LOCATION"));
            const auto ang=triple(one(e,"ORIENTATION"),true);
            lines<<"marker create marker_name="+root+key+" location="+three(loc)+" orientation="+three(ang,true);
        };
        lines<<"defaults coordinate_system default_coordinate_system="+root+"ground";
        emitMarker(begin);
        emitMarker(end);
        const auto position=triple(one(p,"LOCATION"));
        const auto rotation=triple(one(p,"ORIENTATION"),true);
        lines<<"part create rigid_body name_and_position part_name="+root+body+
               " location="+three(position)+" orientation="+three(rotation,true);
        lines<<"defaults coordinate_system default_coordinate_system="+root+body;
        emitMarker(cm);
        QString inertia;
        for (const auto& k:QStringList{"MASS","IXX","IYY","IZZ","IXY","IYZ","IZX"}) {
            if (!m.fields.contains(k) && (k=="IXY" || k=="IYZ" || k=="IZX")) continue;
            const auto value=numeric(one(m,k));
            inertia+=" "+k.toLower()+"="+scalarText(value);
            if (k=="MASS") properties["massKg"]=value;
        }
        lines<<"part create rigid_body mass_properties part_name="+root+body+" center_of_mass_marker="+root+cm+inertia;
        if (pulley.fields.contains("LMEM") || pulley.fields.contains("OMEM")) {
            const auto pos=triple(one(pulley,"LMEM"));
            const auto ori=triple(one(pulley,"OMEM"));
            const auto cmLoc=triple(one(*marks[cm],"LOCATION"));
            const auto cmAng=triple(one(*marks[cm],"ORIENTATION"),true);
            for (int i=0;i<3;++i)
                require(near(pos[i],position[i]+cmLoc[i]) && near(ori[i],rotation[i]) && cmAng[i]==0. &&
                        (cmLoc==Triple{} || rotation==Triple{}),"组件保存位置与当前标记不同，请先更新装配");
        }
    }
    void mechanics()
    {
        const auto& g=unique("CAB_PROFILE");
        const auto& w=unique("CAB_PULLEY");
        const auto& r=unique("CAB_ROUTE");
        allow(g,"INS INSTANCE SYS SYSTEM WID DEP RAD ANG HERTZ_K HERTZ_E HERTZ_CM FRICTION_MU FRICTION_VT");
        allow(w,"INS INSTANCE SYS SYSTEM REF CON CONNECTION DIA PRO INE DEN AXI_ROT FLI FLIP WID DEP RAD ANG "
                "ANGLE_X_ALIGNMENT ANGLE_Y_ALIGNMENT LMEM OMEM MAS IXX IYY IZZ IXY IYZ IZX");
        allow(r,"INS INSTANCE SYS SYSTEM BEG BEGIN TRA THROUGH END DIA DEN YOU RKX RKB RKT DAM VEL PRE PRELOAD SOL FOR FORMULATION GRA INE DIS MES ZON DEL PUL SPA");
        require(id(one(w,"PRO"))==profile && QStringList{"rev","revolute"}.contains(one(w,"CON CONNECTION").toLower()) &&
                QStringList{"geo","geometry"}.contains(one(w,"INE").toLower()) && one(w,"FLI FLIP").toLower()=="off");
        require(triple(one(w,"AXI_ROT"))==Triple{} && numeric(w.fields.value("ANGLE_X_ALIGNMENT","0"))==0. &&
                numeric(w.fields.value("ANGLE_Y_ALIGNMENT","0"))==0.,"请核对轮轴方向与反向穿绕设置");
        for (const auto* k:{"ANG","RAD","WID","DEP"})
            if (w.fields.contains(k)) require(near(numeric(one(w,k)),numeric(one(g,k))),"轮槽参数与引用的轮廓不一致");
        require(QStringList{"dis","discretized"}.contains(one(r,"FOR FORMULATION").toLower()) &&
                QStringList{"aut","auto"}.contains(one(r,"SOL").toLower()) && one(r,"ZON").toLower()=="all" &&
                one(r,"GRA").toLower()=="off" && one(r,"INE").toLower()=="off" && one(r,"DIS").toLower()=="off");
        for (const auto* k:{"PUL","SPA"}) {
            const auto list=splitList(one(r,k));
            require(list.size()==7);
            for (int i=0;i<7;++i) require(numeric(list[i])==i);
        }
        const auto begin=items.value(first.toLower()),end=items.value(last.toLower());
        for (const auto* anchor:{begin,end}) {
            allow(*anchor,"INS INSTANCE SYS SYSTEM REF LEN");
            require(one(*anchor,"LEN").toUpper()=="(NONE)","带收放曲线的锚点请先导出求解模型");
        }
        const auto params=[&](const Entry& e,const QStringList& keys,const QString& kind) {
            QString values;
            QJsonObject data;
            for (const auto& key:keys) {
                const auto name=key.section(' ',0,0).toLower();
                const double value=numeric(one(e,key));
                if (QStringList{"dia","den","you","mes","del","wid","hertz_k","hertz_e","friction_vt"}.contains(name))
                    require(value>0.);
                else if (name!="vel") require(value>=0.);
                data[name]=value;
                values+=" "+name+"="+scalarText(value);
            }
            properties[kind]=data;
            return values;
        };
        const auto groove=params(g,{"WID","DEP","RAD","ANG","HERTZ_K","HERTZ_E","HERTZ_CM","FRICTION_MU","FRICTION_VT"},"groove");
        const auto wheelData=params(w,{"DIA","DEN"},"pulley");
        const auto rope=params(r,{"DIA","DEN","YOU","RKX","RKB","RKT","DAM","VEL","PRE PRELOAD","MES","DEL"},"rope");
        require(numeric(one(r,"DIA"))<numeric(one(w,"DIA")) && numeric(one(r,"VEL"))==0. &&
                numeric(one(g,"FRICTION_MU"))==0.,"请核对初速度、绳径、轮径和轮槽摩擦");
        const auto create=[&](const QString& kind,const QString& name){
            lines<<"amachinery cab "+kind+"cre ins="+name+" use=create";
        };
        create("",system);create("pulley_p ",profile);create("anc ",first);
        create("pulley ",wheel);create("anc ",last);create("cab ",path);
        const auto command=[&](const QString& kind,const QString& name) {
            return "amachinery cab "+kind+" par ins="+name+" sys="+system;
        };
        lines<<command("pulley_p",profile)+groove;
        lines<<command("anc",first)+" ref="+marker(one(*begin,"REF"))+" len=(NONE)";
        lines<<command("pulley",wheel)+" ref="+cm+" con=rev pro="+profile+" ine=geo axi_rot=0,0,0 fli=off"+wheelData;
        lines<<command("anc",last)+" ref="+marker(one(*end,"REF"))+" len=(NONE)";
        lines<<command("cab",path)+" beg="+first+" tra="+wheel+" end="+last+rope+
              " sol=aut for=dis gra=off ine=off dis=off zon=all pul=0,1,2,3,4,5,6 spa=0,1,2,3,4,5,6";
        lines<<"file adams_data_set write file_name=\"expanded.adm\" model_name=."+model<<"quit confirm=no";
        properties["model"]=model;
        properties["system"]=system;
        properties["route"]=path;
        properties["begin"]=first;
        properties["end"]=last;
        properties["wheel"]=wheel;
        properties["carrier"]=body;
        if (w.fields.contains("MAS")) properties["savedWheelMassKg"]=numeric(one(w,"MAS"));
    }
    void solver()
    {
        const auto entries=groups.value("INTEGRATOR");
        if (entries.isEmpty()) return;
        // 展开件用源应用本版的缺省求解设置，不能擅自抹除用户另行指定的数值。
        require(entries.size()==3);
        QSet<QString> seen;
        for (const auto* p:entries) {
            const auto& e=*p;
            require(one(e,"MODEL_NAME")==model);
            if (e.fields.contains("HINIT_TIME_STEP")) {
                allow(e,"HINIT_TIME_STEP CORRECTOR MODEL_NAME PATTERN_FOR_JACOBIAN");
                require(numeric(one(e,"HINIT_TIME_STEP"))==1.e-6 && one(e,"CORRECTOR")=="modified" &&
                        one(e,"PATTERN_FOR_JACOBIAN").remove(' ')=="no,no,no,yes");
                seen.insert("time");
            } else if (e.fields.contains("MAXIT")) {
                allow(e,"MAXIT MODEL_NAME STABILITY TLIMIT");
                require(numeric(one(e,"MAXIT"))==100 && numeric(one(e,"STABILITY"))==.5 && numeric(one(e,"TLIMIT"))==1.);
                seen.insert("equilibrium");
            } else {
                allow(e,"ERROR MODEL_NAME");
                require(numeric(one(e,"ERROR"))==1.e-8);
                seen.insert("initial");
            }
        }
        require(seen.size()==3);
    }
};
// 展开件自带的显示球是离散质点。用实际相邻中心补出绳径，端部连到锚点；
// 轮槽只作显示，段间力、接触、质量和惯量仍完全采用求解数据。
bool addRopeGeometry(QJsonObject& meta,const MotionOcc::NativeMotionDocument& doc,
                     const QJsonObject& info,int segments)
{
    const QString sys=info.value("system").toString()+".";
    const auto base=sys+info.value("route").toString()+" · 绳段 ";
    QMap<QString,QJsonObject> named;
    for (const auto& v:doc.collection("bodies")) {
        const auto b=v.toObject();
        named.insert(b.value("name").toString(),b);
    }
    const auto& first=named[sys+info.value("begin").toString()+".anchor"];
    const auto& last=named[sys+info.value("end").toString()+".anchor"];
    const auto& wheel=named[sys+info.value("wheel").toString()+".pulley"];
    const auto& carrier=named[info.value("carrier").toString()];
    const auto vec=[](const QJsonValue& position) {
        const auto p=position.toObject();
        return Vec(p.value("x").toDouble(),p.value("y").toDouble(),p.value("z").toDouble());
    };
    const auto ropeRadius=info.value("rope").toObject().value("dia").toDouble()/2.;
    const auto g=info.value("groove").toObject();
    const GroovedRim section{info.value("pulley").toObject().value("dia").toDouble()/2.,
        g["wid"].toDouble(),g["dep"].toDouble(),g["rad"].toDouble(),g["ang"].toDouble()*std::acos(-1.)/180.};
    if (!section.valid() || !(ropeRadius>0.) || section.groove<ropeRadius) return false;
    auto graphics=meta.value("shapes").toArray();
    const auto frame=[](const Vec& z) {
        const Vec x=z.unitOrthogonal();
        Mat r;
        r.col(0)=x;r.col(1)=z.cross(x);r.col(2)=z;
        return quaternion(r);
    };
    bool fixed=false;
    for (const auto& item:doc.collection("joints")) {
        const auto j=item.toObject();
        if (j["jointType"]!="Revolute" || j["actionBodyId"]!=wheel["id"] || j["baseBodyId"]!=carrier["id"]) continue;
        const auto axis=vec(j.value("axis"));
        if (fixed || !axis.allFinite() || std::abs(axis.norm()-1.)>1.e-7) return false;
        fixed=true;
        graphics.append(QJsonObject{{"id",graphics.size()},{"kind","PULLEY"},{"bodyId",wheel["id"]},
            {"center",j["origin"]},{"rotation",frame(axis.normalized())},{"name",info["wheel"]},
            {"dimensions",QJsonArray{section.outer,section.outer,section.width}},{"depth",section.depth},
            {"rootRadius",section.groove},{"grooveAngleRad",section.angle},{"nominalPulley",true},{"ringProfile",true}});
    }
    if (!fixed) return false;
    auto previous=first;
    for (int i=1;i<=segments+1;++i) {
        const auto next=i<=segments?named.value(base+QString::number(i)):last;
        const Vec a=vec(previous["centerOfMass"]),b=vec(next["centerOfMass"]),d=b-a;
        if (next.isEmpty() || !d.allFinite() || d.norm()<1.e-8) return false;
        const auto body=(i==1?next:previous)["id"];
        graphics.append(QJsonObject{{"id",graphics.size()},{"kind","CYLINDER"},{"bodyId",body},
            {"center",point(.5*(a+b))},{"rotation",frame(d.normalized())},
            {"name",QStringLiteral("绳路 %1").arg(i)},{"dimensions",QJsonArray{ropeRadius,ropeRadius,d.norm()}}});
        previous=next;
    }
    meta["shapes"]=graphics;
    return true;
}
} // namespace

QString planCableExpansion(const Preview& input,QByteArray& program,QJsonObject& attributes)
{
    program.clear();attributes={};
    if (input.cableRoutes.size()!=1 || !input.cableRoutes.first().toObject()["method"].toString().startsWith("dis"))
        return "请选择单条离散绳路的建模命令";
    try {
        Plan work(input);
        work.collect();
        work.structure();
        work.mechanics();
        work.solver();
        program=(work.lines.join('\n')+"\n").toLatin1();
        attributes=work.properties;
        return {};
    } catch (const Declined& e) {
        return e.why;
    }
}

bool canExpandDiscreteCable(const Preview& input)
{
    QByteArray script;
    QJsonObject attributes;
    return planCableExpansion(input,script,attributes).isEmpty();
}

QString verifyCableExpansion(const Preview& original,Preview& expanded,QJsonObject info)
{
    const auto& doc=expanded.document;
    const auto bodies=doc.collection("bodies");
    const auto links=doc.collection("joints");
    const auto loads=doc.collection("markerLoads");
    const QString system=info["system"].toString()+".";
    const QString line=system+info["route"].toString()+" · 绳段 ";
    int carriers=0,wheels=0,first=0,last=0,segments=0;
    QSet<QString> labels;
    for (const auto& v:bodies) {
        const auto b=v.toObject();
        const auto caption=b["name"].toString();
        const auto mass=b["mass"].toDouble();
        if (caption.startsWith(line)) {
            if (mass<=0. || labels.contains(caption)) return "离散绳的段体质量不完整或重复";
            ++segments;
            labels.insert(caption);
        }
        if (caption==info["carrier"].toString() && near(mass,info["massKg"].toDouble())) ++carriers;
        if (caption==system+info["wheel"].toString()+".pulley" && mass>0. &&
            (!info.contains("savedWheelMassKg") || near(mass,info["savedWheelMassKg"].toDouble()))) ++wheels;
        if (caption==system+info["begin"].toString()+".anchor") ++first;
        if (caption==system+info["end"].toString()+".anchor") ++last;
    }
    QMap<QString,int> count;
    for (const auto& entry:expanded.records) ++count[entry.type];
    if (expanded.model!=original.model || carriers!=1 || wheels!=1 || first!=1 || last!=1 ||
        segments<2 || count["GFORCE"]!=segments-1 || count["JPRIM"]!=segments-1 ||
        count["VFORCE"]!=segments || loads.size()!=2*segments-1 || links.size()!=count["JOINT"]+segments-1 ||
        !doc.collection("pulleyCables").isEmpty() || !doc.collection("contacts").isEmpty())
        return "展开后的支座、段体、导向约束或载荷不完整，未写入当前模型";
    for (int k=1;k<=segments;++k) if (!labels.contains(line+QString::number(k)))
        return "绳段序列不连续，请复核源程序的网格设置";
    info["segments"]=segments;
    info["intersegmentLoads"]=segments-1;
    info["grooveLoads"]=segments;
    info["sourceVersion"]=expanded.inputs.first().version;
    info["sourceHash"]=QString::fromLatin1(original.inputs.first().digest.toHex());
    expanded.cableRoutes=original.cableRoutes;
    expanded.warnings.prepend(QStringLiteral("已展开 %1 段离散绳，含 %2 个段间力和 %1 个轮槽力。请另行核对工况、积分步长与轮槽接触")
                              .arg(segments).arg(segments-1));
    auto meta=doc.root.value("modelMigration").toObject();
    if (!addRopeGeometry(meta,doc,info,segments))
        return "未能确认轮轴、槽型或相邻绳段的位置，已停止写入";
    meta["cableExpansion"]=info;
    meta["cableRoutes"]=expanded.cableRoutes;
    meta["warnings"]=QJsonArray::fromStringList(expanded.warnings);
    meta["differences"]=expanded.problemCount(false);
    expanded.document.root["modelMigration"]=meta;
    return {};
}
} // namespace MxMotionExt::Migration
