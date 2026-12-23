#include "MotionMapping_p.h"
#include "MotionSheave.h"
#include "Engine/NativePulleyPath.h"
#include <cmath>
#include <algorithm>
#include "Engine/NativeWinchCurve.h"

namespace MxMotionExt::Migration {
namespace {
// 卷筒输入为相对原长的累计放绳量。仅把可精确表达的时间阶跃转成原生节点，
// 不对含机械反馈的状态变量采样，也不把速度积分猜作绳长。
struct Ramp { double begin,end,delta; bool fifth; };
bool payoutSchedule(Entry& variable,const Units& u,const QString& prefix,QJsonObject& law)
{
    checkFields(variable,"VARIABLE_NAME ADAMS_ID FUNCTION COMMENTS");
    if (variable.level==Level::Blocked) return false;
    QString source=field(variable,"FUNCTION").toLower().trimmed();
    if (source.isEmpty() || source.size()>4096) return false;
    QVector<Ramp> ramps;
    double initial=0.;
    const auto constant=[](const QString& token,double& value) {
        QString formula;
        return !token.isEmpty() && compileFormula(token,1.,1.,formula,&value) && std::isfinite(value);
    };
    const auto wrapped=[](const QString& text) {
        if (!text.startsWith('(') || !text.endsWith(')')) return false;
        int depth=0;
        for (int i=0;i<text.size();++i) {
            if (text[i]=='(') ++depth;
            if (text[i]==')' && (--depth<0 || (depth==0 && i+1<text.size()))) return false;
        }
        return depth==0;
    };
    std::function<bool(QString,double,int)> collect=[&](QString text,double factor,int level) {
        if (level>48 || !std::isfinite(factor)) return false;
        text=text.trimmed();
        if (text.isEmpty()) return false;
        if (wrapped(text)) return collect(text.mid(1,text.size()-2),factor,level+1);
        int depth=0,add=-1,product=-1;
        QChar prior;
        for (int i=0;i<text.size();++i) {
            const auto c=text[i];
            if (c.isSpace()) continue;
            if (c=='(') ++depth;
            if (c==')' && --depth<0) return false;
            if (!depth) {
                if ((c=='+' || c=='-') && (prior.isDigit() || prior=='.' || prior==')')) add=i;
                if (c=='*' || c=='/') product=i;
            }
            prior=c;
        }
        if (depth) return false;
        if (add>=0) return collect(text.left(add),factor,level+1) &&
            collect(text.mid(add+1),text[add]=='+'?factor:-factor,level+1);
        if (text.startsWith('+') || text.startsWith('-'))
            return collect(text.mid(1),text.front()=='-'?-factor:factor,level+1);
        double value=0;
        if (product>=0) {
            const auto left=text.left(product).trimmed(),right=text.mid(product+1).trimmed();
            if (text[product]=='*' && constant(left,value)) return collect(right,value*factor,level+1);
            if (!constant(right,value) || (text[product]=='/' && value==0.)) return false;
            return collect(left,text[product]=='/'?factor/value:factor*value,level+1);
        }
        const auto open=text.indexOf('(');
        const auto name=text.left(open).trimmed();
        if (open<1 || (name!="step" && name!="step5")) {
            if (!constant(text,value)) return false;
            initial+=factor*value;
            return std::isfinite(initial);
        }
        if (!wrapped(text.mid(open))) return false;
        auto args=splitList(text.mid(open+1,text.size()-open-2));
        if (args.size()!=5) return false;
        const auto clock=args[0].trimmed();
        static const QRegularExpression axis(R"(^(?:time|t)\s*(?:([+-])\s*(\d+(?:\.\d*)?|\.\d+)(?:([eE][+-]?\d+))?)?$)");
        const auto match=axis.match(clock);
        if (!match.hasMatch()) return false;
        double offset=0.,t0=0.,t1=0.,y0=0.,y1=0.;
        if (!match.captured(1).isEmpty() &&
            !number(match.captured(1)+match.captured(2)+match.captured(3),offset)) return false;
        if (!constant(args[1],t0) || !constant(args[2],y0) || !constant(args[3],t1) || !constant(args[4],y1))
            return false;
        t0=(t0-offset)*u.time;
        t1=(t1-offset)*u.time;
        if (!(t0>=0. && t1>t0 && std::isfinite(t1))) return false;
        initial+=factor*y0;
        const double delta=factor*(y1-y0)*u.length;
        if (!std::isfinite(initial) || !std::isfinite(delta)) return false;
        ramps.append({t0,t1,delta,name=="step5"});
        return true;
    };
    if (!collect(source,1.,0) || initial!=0. || ramps.isEmpty()) return false;
    std::sort(ramps.begin(),ramps.end(),[](const Ramp& a,const Ramp& b){return a.begin<b.begin;});
    QJsonArray values;
    values.append(QJsonArray{0.,0.});
    double last=0.,amount=0.;
    for (const auto& ramp:ramps) {
        if (ramp.begin<last || ramp.fifth!=ramps.front().fifth) return false;
        if (ramp.begin>last) values.append(QJsonArray{ramp.begin,amount});
        amount+=ramp.delta;
        last=ramp.end;
        values.append(QJsonArray{last,amount});
    }
    law[prefix+"PayoutEnabled"]=true;
    law[prefix+"Payout"]=values;
    law[prefix+"Interpolation"]=ramps.front().fifth?"QuinticRest":"CubicRest";
    return true;
}

QString nameOf(QString name)
{
    name=unquote(name);
    return name.section('.',-1).trimmed().toLower();
}
QStringList via(const Entry& row)
{
    auto list=splitList(field(row,"TRA THROUGH"));
    for (auto& n:list) n=unquote(n).trimmed();
    list.removeAll(QString());
    return list;
}

QString chainKey(const Entry& e)
{
    return nameOf(field(e,"SYS SYSTEM"))+"|"+nameOf(e.key);
}

double quantity(Entry& e,const QString& keys,double scale,const QString& dimension)
{
    auto text=field(e,keys).simplified().toLower();
    double raw=0.;
    if (number(text,raw) && std::isfinite(raw*scale)) return raw*scale;
    static const QRegularExpression withUnit(R"(^\(\s*([-+.0-9e]+)\s+(.+)\)$)");
    const auto match=withUnit.match(text);
    if (match.hasMatch() && number(match.captured(1),raw)) {
        const auto unit=QString(match.captured(2)).remove(" ").replace("**","^");
        if (dimension=="length") {
            if (unit=="m") return raw*1000.;
            if (unit=="mm") return raw;
            if (unit=="cm") return raw*10;
            if (unit=="in") return raw*25.4;
        }
        if (dimension=="force") {
            if (unit=="n") return raw;
            if (unit=="kn") return raw*1000.;
        }
        if (dimension=="pressure") {
            if (unit=="pa" || unit=="n/1m^2" || unit=="n/m^2") return raw*1.e-6;
            if (unit=="mpa" || unit=="n/1mm^2" || unit=="n/mm^2") return raw;
            if (unit=="gpa") return raw*1000.;
        }
    }
    e.issue(QStringLiteral("请核对 %1 的数值和量纲").arg(keys.section(' ',0,0)));
    return 0.;
}

struct Sheave:GroovedRim {
    bool properties(Entry& wheel,const Units& u,const Mat& spindle,double& mass,Mat& tensor) const {
        const auto method=field(wheel,"INE INERTIA").toLower();
        const bool explicitMass=method=="user" || method=="usr" || method=="mass";
        if (explicitMass || (wheel.variant=="PACKAGED" && wheel.fields.contains("MAS") &&
                wheel.fields.contains("IXX") && wheel.fields.contains("IYY") && wheel.fields.contains("IZZ"))) {
            mass=scalar(wheel,"MAS MASS",0,true)*u.mass;
            const auto x=scalar(wheel,"IXX",0,true),y=scalar(wheel,"IYY",0,true),z=scalar(wheel,"IZZ",0,true);
            const auto xy=-scalar(wheel,"IXY"),xz=-scalar(wheel,"IZX"),yz=-scalar(wheel,"IYZ");
            Mat local;
            local<<x,xy,xz,xy,y,yz,xz,yz,z;
            tensor=(u.mass*u.length*u.length)*spindle*local*spindle.transpose();
            wheel.notes<<QStringLiteral("采用轮体给定质量和中心惯量");
        } else {
            if (method!="geo" && method!="geometry") {
                wheel.issue(QStringLiteral("缺少轮体质量属性或密度计算方式"));return false;
            }
            const double density=scalar(wheel,"DEN DENSITY",0,true)*u.density();
            if (!(density>0)) return false;
            // 每段外半径对轴向坐标是一次函数，转动惯量被积式最高四次，三点高斯积分足够。
            const auto profile=section();
            double iz=0.,ix=0.;
            mass=0.;
            const double pi=std::acos(-1.),inner=bore()*bore();
            const double roots[]={-std::sqrt(.6),0.,std::sqrt(.6)};
            const double weights[]={5./9.,8./9.,5./9.};
            Point start{profile.front().x,0.};
            for (const auto& end:profile) {
                for (int i=0;i<3;++i) {
                    const double x=.5*(1.+roots[i]);
                    const double z=start.y+x*(end.y-start.y),radius=start.x+x*(end.x-start.x);
                    const double dm=density*pi*(radius*radius-inner)*(end.y-start.y)*weights[i];
                    mass+=dm;
                    iz+=.5*dm*(radius*radius+inner);
                    ix+=dm*(.25*(radius*radius+inner)+z*z);
                }
                start=end;
            }
            // 标向薄片的平面一阶和二阶矩，随后将惯量移至整体质心。
            const auto flag=indicator();
            const double thickness=flagWidth(),density2=density*thickness;
            double area=0.,xx=0.,yy=0.,xy=0.;
            Vec first=Vec::Zero();
            for (size_t i=0;i<flag.size();++i) {
                const auto a=flag[i],b=flag[(i+1)%flag.size()];
                const auto twice=a.x*b.y-a.y*b.x;
                area+=.5*twice;
                first+=Vec(a.x+b.x,a.y+b.y,0.)*(twice*density2/6.);
                xx+=density2*twice*(a.x*a.x+a.x*b.x+b.x*b.x)/12.;
                yy+=density2*twice*(a.y*a.y+a.y*b.y+b.y*b.y)/12.;
                xy+=density2*twice*(2.*a.x*a.y+a.x*b.y+b.x*a.y+2.*b.x*b.y)/24.;
            }
            if (!(area>0.)) return false;
            mass+=area*density2;
            const double zz=area*density2*thickness*thickness/12.;
            Mat centered=Vec(ix+yy+zz,ix+xx+zz,iz+xx+yy).asDiagonal();
            centered(0,1)=centered(1,0)=-xy;
            centered-=(first.squaredNorm()*Mat::Identity()-first*first.transpose())/mass;
            if (!centered.allFinite()) return false;
            // 标准轮几何模式的回写顺序为最大、中间、最小主惯量。以实例安装坐标系解释。
            const Vec axes=Eigen::SelfAdjointEigenSolver<Mat>(centered,Eigen::EigenvaluesOnly).eigenvalues().reverse();
            tensor=spindle*axes.asDiagonal()*spindle.transpose();
            wheel.issue(QStringLiteral("按标准轮槽、中心孔和密度计算质量及主惯量，请核对自定义轮毂"),false);
        }
        if (!(mass>0 && std::isfinite(mass) && tensor.allFinite())) return false;
        const Vec eig=Eigen::SelfAdjointEigenSolver<Mat>(tensor,Eigen::EigenvaluesOnly).eigenvalues();
        return eig.minCoeff()>0 && eig.maxCoeff()<=eig.sum()*.5*(1.+1.e-7);
    }
};

using V=MotionOcc::PulleyPath::V;
V vector(const Vec& v) {return {v.x(),v.y(),v.z()};}
} // namespace

bool classifyCable(Entry& row,const QString& verb)
{
    auto tokens=verb.split(' ',QString::SkipEmptyParts);
    if (tokens.size()<3 || tokens[0]!="amachinery" || (tokens[1]!="cab" && tokens[1]!="cable"))
        return false;
    const QString operation=tokens.takeLast();
    if (tokens.size()>3) return false;
    const auto domain=tokens.value(2);
    static const QMap<QString,QString> roles{{"pulley_p","CAB_PROFILE"},{"pulley_profile","CAB_PROFILE"},
        {"anc","CAB_ANCHOR"},{"anchor","CAB_ANCHOR"},{"pulley","CAB_PULLEY"},
        {"cab","CAB_ROUTE"},{"cable","CAB_ROUTE"},{"","CAB_SYSTEM"}};
    if (!roles.contains(domain)) return false;
    row.type=roles.value(domain);
    row.key=field(row,"INS INSTANCE");
    if (row.key.isEmpty()) row.issue(QStringLiteral("线缆定义缺少实例名称"));
    if (operation=="cre" || operation=="create") {
        row.variant=row.type;
        if (row.type!="CAB_SYSTEM") row.type="CAB_CREATE";
        checkFields(row,"INS INSTANCE USE");
        if (field(row,"USE","create").toLower()!="create")
            row.issue(QStringLiteral("需要核对线缆实例的创建方式"));
        row.notes<<QStringLiteral("实例声明，参数由同名定义提供");
    } else if (operation!="par" && operation!="parameters" && operation!="parameter") {
        row.issue(QStringLiteral("未识别的线缆操作，未执行"));
    }
    return true;
}

void indexCableRoutes(Preview& out)
{
    // 条件分支或引用缺失时仍展示原始轮序。该清单不表示绳路已装配、已求解。
    for (auto& row:out.records) if (row.type=="CAB_ROUTE") {
        const auto list=via(row);
        const auto start=field(row,"BEG BEGIN"),end=field(row,"END");
        const auto method=field(row,"FOR FORMULATION").toLower();
        const auto label=method.startsWith("sim")?QStringLiteral("简化绳"):
            method.startsWith("dis")?QStringLiteral("离散绳"):QStringLiteral("待核对绳型");
        QStringList names{start};names.append(list);names.append(end);
        row.notes<<label+QStringLiteral("，%1 个滑轮，").arg(list.size())+names.join(" → ");
        out.cableRoutes.append(QJsonObject{{"name",row.key},{"file",row.file},{"line",row.line},
            {"method",method},{"begin",start},{"via",QJsonArray::fromStringList(list)},{"end",end},
            {"diameter",field(row,"DIA DIAMETER")},{"preload",field(row,"PRE PRELOAD")},
            {"system",field(row,"SYS SYSTEM")}});
    }
}

namespace {
QString systemName(const Entry& e)
{
    return e.type=="CAB_SYSTEM"?nameOf(e.key):nameOf(field(e,"SYS SYSTEM"));
}

QString declaration(const Entry& e)
{
    return e.type+"|"+systemName(e)+"|"+nameOf(e.key);
}

// 比较两个独立装配结果。容差仅吸收文本导出时舍去的尾数。
bool sameCableValue(const QJsonValue& a,const QJsonValue& b)
{
    if (a==b) return true;
    if (a.type()!=b.type()) return false;
    const auto near=[](double x,double y) {
        return std::isfinite(x) && std::isfinite(y) &&
            std::abs(x-y)<=1.e-11+2.e-9*std::max(std::abs(x),std::abs(y));
    };
    if (a.isDouble()) return near(a.toDouble(),b.toDouble());
    if (a.isArray()) {
        const auto x=a.toArray(),y=b.toArray();
        if (x.size()!=y.size()) return false;
        for (int i=0;i<x.size();++i) if (!sameCableValue(x.at(i),y.at(i))) return false;
        return true;
    }
    if (a.isObject()) {
        const auto x=a.toObject(),y=b.toObject();
        if (x.size()!=y.size()) return false;
        for (auto it=x.constBegin();it!=x.constEnd();++it) {
            const auto other=y.value(it.key());
            if (it.key()=="sourceDamping" && other.isString() && it.value().isString()) {
                bool first=false,second=false;
                const double l=it.value().toString().toDouble(&first),r=other.toString().toDouble(&second);
                if (first && second && near(l,r)) continue;
            }
            if (!sameCableValue(it.value(),other)) return false;
        }
        return true;
    }
    return false;
}

// 同一台架中用两个系统名重新声明绳路时，不能再靠实例名去重。
// 按支承和真实切点比较正反两个方向，不依赖临时生成的轮体编号。
QString installedCableKey(const Marker& first,const Marker& last,const QVector<int>& shafts,
                          const std::vector<V>& centers,const std::vector<MotionOcc::PulleyPath::Span>& spans)
{
    const auto position=[](const V& p) {
        const auto n=[](double x){return QString::number(std::abs(x)<5.e-8?0.:x,'f',7);};
        return n(p.x())+","+n(p.y())+","+n(p.z());
    };
    QStringList mount{QString::number(first.body)+":"+position(vector(first.p))};
    for (int i=0;i<shafts.size();++i) mount<<QString::number(shafts[i])+":"+position(centers[size_t(i)]);
    mount<<QString::number(last.body)+":"+position(vector(last.p));
    QStringList trace;
    for (const auto& s:spans) trace<<position(s.start)<<position(s.end);
    const auto forward=mount.join("|")+"@"+trace.join("|");
    std::reverse(mount.begin(),mount.end());
    std::reverse(trace.begin(),trace.end());
    return qMin(forward,mount.join("|")+"@"+trace.join("|"));
}

bool sameCableReferences(const Entry& a,const Entry& b,const QString& model)
{
    auto ref=[&](const Entry& e,const QString& key) {
        const auto value=field(e,key);
        return value.isEmpty()?QString{}:normalized(modelPath(value,model));
    };
    if (a.type=="CAB_PULLEY" || a.type=="CAB_ANCHOR")
        if (ref(a,"REF REFERENCE")!=ref(b,"REF REFERENCE")) return false;
    if (a.type=="CAB_PULLEY" && nameOf(field(a,"PRO PROFILE"))!=nameOf(field(b,"PRO PROFILE"))) return false;
    if (a.type=="CAB_ROUTE") {
        for (const auto* key:{"BEG BEGIN","END"})
            if (nameOf(field(a,key))!=nameOf(field(b,key))) return false;
        const auto p=via(a),q=via(b);
        if (p.size()!=q.size()) return false;
        for (int i=0;i<p.size();++i) if (nameOf(p[i])!=nameOf(q[i])) return false;
        for (const auto* key:{"GRA","INE"})
            if (logical(field(a,key,"on"))!=logical(field(b,key,"on"))) return false;
    }
    // 同一强度乘积、等效轴向刚度或空载张力不能证明输入相同。
    for (const auto* key:{"DEN DENSITY","YOU YOUNGS_MODULUS","RKX","RKB","RKT","DAM","VEL",
                            "HERTZ_K","HERTZ_E","HERTZ_CM","FRICTION_MU","FRICTION_VT"}) {
        const auto x=field(a,key),y=field(b,key);
        if (x==y) continue;
        bool fx=false,fy=false;
        const double vx=x.toDouble(&fx),vy=y.toDouble(&fy);
        if (!fx || !fy || !sameCableValue(vx,vy)) return false;
    }
    return true;
}
} // namespace

void Mapper::buildCableRoutes()
{
    // 两个完整来源可以互相复核，不能把各缺一半的绳路拼成一个看似可用的系统。
    QSet<QString> direct,packed;
    for (const auto* e:rows) if (e->type.startsWith("CAB_") && e->type!="CAB_CREATE")
        (e->variant=="PACKAGED"?packed:direct).insert(systemName(*e));
    const auto mixed=direct.intersect(packed);
    if (mixed.isEmpty()) { buildCableSet();return; }

    QMap<QString,Entry*> declarations,instances;
    QSet<QString> complete;
    for (auto* e:rows) {
        if (!e->type.startsWith("CAB_") || e->type=="CAB_CREATE" || !mixed.contains(systemName(*e))) continue;
        const auto id=declaration(*e);
        auto& group=e->variant=="PACKAGED"?instances:declarations;
        if (group.contains(id)) {
            group[id]->issue("同名线缆定义重复，无法确定传力来源");
            e->issue("同名线缆定义重复，无法确定传力来源");
        }
        group.insert(id,e);
        if (e->type=="CAB_ROUTE") complete.insert(systemName(*e));
    }
    if (declarations.keys()!=instances.keys() || complete!=mixed) {
        for (auto* e:declarations) e->issue("两套线缆来源不完整，请单独提供完整系统");
        for (auto* e:instances) e->issue("两套线缆来源不完整，请单独提供完整系统");
        return;
    }
    for (auto it=declarations.cbegin();it!=declarations.cend();++it) {
        auto* item=it.value();
        auto* instance=instances.value(it.key());
        if (!sameCableReferences(*item,*instance,modelName)) {
            item->issue("绳端、轮序或材料参数与组件定义不同，请核对两份来源");
            instance->issue("相同线缆实例的参数不同，请保留一套定义");
        }
        if (item->level==Level::Blocked || instance->level==Level::Blocked) return;
        cableAliases.insert(item);
    }

    Mapper alternate=*this;
    const auto all=rows;
    rows.clear();
    alternate.rows.clear();
    QVector<Entry> isolated;
    isolated.reserve(all.size());
    for (auto* item:all) {
        if (cableAliases.contains(item)) {
            alternate.rows.append(item);
            continue;
        }
        rows.append(item);
        if (item->type=="VARIABLE" || (item->type.startsWith("CAB_") &&
            (item->type=="CAB_CREATE" || !mixed.contains(systemName(*item))))) {
            isolated.append(*item);
            alternate.rows.append(&isolated.last());
        }
    }
    const int bodies=objects.value("bodies").size(),jointsBefore=objects.value("joints").size();
    const int visuals=visual.size(),cables=objects.value("pulleyCables").size();
    alternate.buildCableSet();
    buildCableSet();
    rows=all;
    if (!options.allowCableApproximation) return;
    bool same=objects.value("pulleyCables").size()>cables && visual.size()==alternate.visual.size();
    const auto compare=[&](const QString& group,int offset) {
        const auto actual=objects.value(group),other=alternate.objects.value(group);
        if (actual.size()!=other.size()) return false;
        for (int i=offset;i<actual.size();++i) if (!sameCableValue(actual[i],other[i])) return false;
        return true;
    };
    same=same && compare("bodies",bodies) && compare("joints",jointsBefore) && compare("pulleyCables",cables);
    for (int i=visuals;same && i<visual.size();++i) same=sameCableValue(visual.at(i),alternate.visual.at(i));
    for (const auto* item:alternate.rows) if (item->level==Level::Blocked) same=false;
    for (auto it=declarations.cbegin();it!=declarations.cend();++it) {
        auto* other=instances.value(it.key());
        if (other->level==Level::Blocked || it.value()->targets!=other->targets) same=false;
    }
    if (!same) {
        for (auto* e:instances) if (e->type=="CAB_ROUTE")
            e->issue("两套定义的绳路、轮体、预紧或收放不一致，不能重复施力");
        return;
    }
    QSet<QPair<int,int>> secondary;
    for (auto it=declarations.cbegin();it!=declarations.cend();++it) {
        auto* e=it.value();
        auto* owner=instances.value(it.key());
        e->notes<<QStringLiteral("与第 %1 行的组件一致，共用同一套模型对象").arg(owner->line);
        if (e->type!="CAB_ROUTE") continue;
        owner->notes<<QStringLiteral("已与第 %1 行的绳路核对，仅建立一套传力关系").arg(e->line);
        secondary.insert(qMakePair(e->file,e->line));
    }
    QJsonArray once;
    for (const auto& v:out.cableRoutes) {
        const auto route=v.toObject();
        if (!secondary.contains(qMakePair(route.value("file").toInt(),route.value("line").toInt()))) once.append(v);
    }
    out.cableRoutes=once;
}

void Mapper::buildCableSet()
{
    QMap<QString,Entry*> anchors,wheels,profiles,paths;
    QSet<QString> systems;
    QSet<int> meshBodies;
    for (const auto& contact:objects.value("contacts")) {
        if (contact.contains("analyticContact")) continue;
        meshBodies.insert(contact.value("actionBodyId").toInt(-1));
        meshBodies.insert(contact.value("baseBodyId").toInt(-1));
    }
    QSet<QString> declarations,defined;
    for (auto* entry:rows) {
        auto& e=*entry;
        if (!e.type.startsWith("CAB_")) continue;
        if (e.type=="CAB_SYSTEM") {
            if (systems.contains(nameOf(e.key))) e.issue(QStringLiteral("线缆系统重复，请核对原始声明与展开组件"));
            checkFields(e,"INS INSTANCE USE ORIGIN COMPONENTS");
            systems.insert(nameOf(e.key));
            e.notes<<QStringLiteral("保留线缆系统和实例的从属关系");
            continue;
        }
        if (e.type=="CAB_CREATE") {
            const auto id=e.variant+"|"+nameOf(e.key);
            if (declarations.contains(id)) e.issue(QStringLiteral("同名线缆实例重复声明"));
            declarations.insert(id);
            continue;
        }
        auto* set=e.type=="CAB_ANCHOR"?&anchors:e.type=="CAB_PULLEY"?&wheels:e.type=="CAB_PROFILE"?&profiles:&paths;
        const auto key=chainKey(e);
        if (set->contains(key)) {
            const auto message=QStringLiteral("存在多个参数分支，需先在源端选定工况并展开");
            e.issue(message);(*set)[key]->issue(message);
            continue;
        }
        defined.insert(e.type+"|"+nameOf(e.key));
        set->insert(key,&e);
    }
    for (auto* entry:rows) {
        auto& e=*entry;
        if (e.type=="CAB_CREATE" && !defined.contains(e.variant+"|"+nameOf(e.key)))
            e.issue(QStringLiteral("线缆实例缺少参数定义"));
    }
    if (paths.isEmpty()) {
        for (auto* row:rows) if (row->type.startsWith("CAB_"))
            row->issue(QStringLiteral("未找到完整绳路，请补齐起端、滑轮和终端"));
        return;
    }
    // 独立展开的辅助体或施力元件不是属性行，不能同时写入高级绳路。
    if (command) {
        static const QSet<QString> physical{"PART","FLEX_BODY","MOTION","SFORCE","GFORCE","VFORCE",
            "VTORQUE","JOINT","JPRIM","COUPLER","BUSHING","FIELD","SPRINGDAMPER","CONTACT"};
        QMap<QString,Entry*> owned;
        for (auto* part:paths) owned.insert(systemName(*part)+"."+nameOf(part->key),part);
        for (auto* part:wheels) owned.insert(systemName(*part)+"."+nameOf(part->key),part);
        for (auto* part:anchors) owned.insert(systemName(*part)+"."+nameOf(part->key),part);
        for (auto* row:rows) {
            if (!physical.contains(row->type)) continue;
            const auto path=reference(row->key);
            const auto prefix=normalized(modelName)+".";
            if (!path.startsWith(prefix)) continue;
            const auto local=path.mid(prefix.size());
            if (local.count('.')<2) continue;
            auto* parent=owned.value(local.section('.',0,1),nullptr);
            if (!parent) continue;
            row->issue("发现组件下独立展开的运动体、连接或力，请单独导入一套定义");
            parent->issue("同一组件同时包含展开的物理对象，无法排除重复施力");
        }
    }
    QSet<QString> routes;
    QMap<QString,Entry*> installedPaths;
    QSet<Entry*> referenced;
    const auto lookup=[](const QMap<QString,Entry*>& items,const QString& system,const QString& ref)->Entry* {
        return items.value(system+"|"+nameOf(ref),nullptr);
    };
    QSet<QString> retainedWheels;
    QMap<QString,int> mountedWheels;
    for (auto* route:paths) {
        Entry& e=*route;
        checkFields(e,"INS INSTANCE SYS SYSTEM BEG BEGIN TRA THROUGH END DIA DIAMETER DEN DENSITY YOU YOUNGS_MODULUS RKX RKB RKT DAM VEL PRE PRELOAD SOL FOR FORMULATION GRA INE DIS DISENGAGEMENT MES ZON DEL PUL SPA");
        const auto sys=nameOf(field(e,"SYS SYSTEM"));
        if (!systems.contains(sys)) {e.issue(QStringLiteral("缺少所属线缆系统"));continue;}
        const auto belongs=[&](const QString& ref) {
            if (!ref.startsWith('.')) return true;
            const auto owner=normalized(ref.section('.',0,-2));
            return owner==normalized(modelName) || owner==normalized(modelName)+"."+sys;
        };
        bool foreign=!belongs(e.key) || !belongs(field(e,"SYS SYSTEM")) ||
                     !belongs(field(e,"BEG BEGIN")) || !belongs(field(e,"END"));
        for (const auto& name:via(e)) foreign|=!belongs(name);
        if (foreign) {e.issue(QStringLiteral("发现跨模型的绳路引用，请先合并所属装配"));continue;}
        const auto method=field(e,"FOR FORMULATION").toLower();
        if (method!="sim" && method!="simplified") {
            e.issue(canExpandDiscreteCable(out)?QStringLiteral("请允许本机源程序展开绳段与轮槽载荷，或选择已展开的 ADM 文件"):
                    QStringLiteral("离散绳需保留网格、质量、弯扭及轮槽接触，请在原环境导出展开后的 ADM 文件"));
            continue;
        }
        if (!options.allowCableApproximation) {
            e.issue(QStringLiteral("此绳路需确认采用本地滑轮拉索并核对等效阻尼"));
            continue;
        }
        auto* begin=lookup(anchors,sys,field(e,"BEG BEGIN"));
        auto* end=lookup(anchors,sys,field(e,"END"));
        const auto order=via(e);
        if (!begin || !end || begin==end || order.isEmpty() || order.size()>16) {
            e.issue(QStringLiteral("需要两个不同的绳端和一至十六个已定义滑轮"));
            continue;
        }
        QStringList chain{nameOf(begin->key)};
        for (const auto& name:order) chain<<nameOf(name);
        chain<<nameOf(end->key);
        auto inverse=chain;
        std::reverse(inverse.begin(),inverse.end());
        const auto routeKey=sys+"|"+qMin(chain.join("|"),inverse.join("|"));
        if (routes.contains(routeKey)) {
            e.issue(QStringLiteral("同一路径重复定义，请确认绳索数量后再导入"));
            continue;
        }
        routes.insert(routeKey);
        const auto disengage=field(e,"DIS DISENGAGEMENT","on").toLower();
        if (!QStringList{"on","off","yes","no","true","false","0","1"}.contains(disengage)) {
            e.issue(QStringLiteral("无法识别滑轮脱离设置"));continue;
        }
        const bool maintain=!logical(disengage);
        QJsonObject schedule;
        QVector<Entry*> winches;
        auto attachment=[&](Entry& entry,bool terminal)->Marker* {
            checkFields(entry,"INS INSTANCE SYS SYSTEM REF REFERENCE LEN LENGTH");
            const auto length=field(entry,"LEN LENGTH","(none)").toLower();
            if (length!="(none)" && length!="none" && length!="0") {
                Entry* variable=nullptr;
                const auto key=reference(length);
                for (auto* candidate:rows) if (candidate->type=="VARIABLE" && reference(candidate->key)==key) {
                    if (variable) {entry.issue(QStringLiteral("卷扬引用了同名变量，请明确所属模型"));return nullptr;}
                    variable=candidate;
                }
                if (!variable || variable->suppressed) {
                    entry.issue(QStringLiteral("找不到卷扬使用的放绳量变量 %1").arg(length));
                    return nullptr;
                }
                const QString prefix=terminal?"endWinch":"winch";
                if (!payoutSchedule(*variable,u,prefix,schedule)) {
                    entry.issue(QStringLiteral("收放绳量需从零开始，可使用不重叠的同阶三次或五次时间阶跃"));
                    variable->issue(QStringLiteral("无法还原卷扬的放绳函数，请核对时间、单位和状态反馈"));
                    return nullptr;
                }
                entry.notes<<QStringLiteral("%1按 %2 的全局时间曲线收放，正值放出").arg(terminal?"末端":"首端",shortName(key));
                winches.append(variable);
            }
            return findMarker(entry,field(entry,"REF REFERENCE"));
        };
        const auto* first=attachment(*begin,false);
        const auto* last=attachment(*end,true);
        if (!first || !last) {e.issue(QStringLiteral("请补齐绳端位置或卷扬律"));continue;}
        const double diameter=quantity(e,"DIA DIAMETER",u.length,"length");
        const double preload=quantity(e,"PRE PRELOAD",u.force,"force");
        const double modulus=quantity(e,"YOU YOUNGS_MODULUS",u.force/(u.length*u.length),"pressure");
        const double multiplier=scalar(e,"RKX",1.);
        if (diameter<=0 || preload<0 || modulus<=0 || multiplier<=0 || scalar(e,"VEL",0)!=0 ||
            !std::isfinite(options.equivalentCableDamping) || options.equivalentCableDamping<0) {
            e.issue(QStringLiteral("请核对绳径、预紧、弹性模量、初速度和阻尼"));
            continue;
        }
        QJsonArray pulleys;
        QVector<int> shafts;
        std::vector<V> centers,axes;
        std::vector<double> radii;
        std::vector<int> sides;
        QVector<Entry*> used{begin,end};
        used+=winches;
        bool friction=false;
        std::vector<bool> keep;
        if (logical(field(e,"GRA","on")) || logical(field(e,"INE","on")))
            e.issue(QStringLiteral("当前拉索不计绳索自重和分布惯量，请另行核对"),false);
        QSet<QString> seen;
        for (const auto& name:order) {
            auto* wheel=lookup(wheels,sys,name);
            if (!wheel || seen.contains(nameOf(name))) {
                e.issue(QStringLiteral("轮序中有缺失或重复的滑轮 %1").arg(name));
                continue;
            }
            seen.insert(nameOf(name));
            checkFields(*wheel,"INS INSTANCE SYS SYSTEM REF REFERENCE CON CONNECTION DIA DIAMETER PRO PROFILE INE DEN MAS AXI_ROT IXX IYY IZZ IXY IYZ IZX FLI FLIP DEP WID RAD ANG LMEM OMEM INSTANCE_LOCATION INSTANCE_ORIENTATION ANGLE_X_ALIGNMENT ANGLE_Y_ALIGNMENT");
            if (std::abs(scalar(*wheel,"ANGLE_X_ALIGNMENT"))+std::abs(scalar(*wheel,"ANGLE_Y_ALIGNMENT"))>1.e-10)
                wheel->issue(QStringLiteral("滑轮有附加偏角，请核对轴心"));
            if (!belongs(field(*wheel,"PRO PROFILE"))) wheel->issue(QStringLiteral("轮槽引用跨越所属模型"));
            auto* profile=lookup(profiles,sys,field(*wheel,"PRO PROFILE"));
            auto* pivot=findMarker(*wheel,field(*wheel,"REF REFERENCE"));
            if (!profile || !pivot) {e.issue(QStringLiteral("滑轮 %1 缺少轮槽或轴心参考").arg(name));continue;}
            checkFields(*profile,"INS INSTANCE SYS SYSTEM WID WIDTH DEP RAD ANG HERTZ_K HERTZ_E HERTZ_CM FRICTION_MU FRICTION_VT");
            const auto connection=field(*wheel,"CON CONNECTION").toLower();
            if (connection!="rev" && connection!="revolute" && connection!="fix" && connection!="fixed")
                wheel->issue(QStringLiteral("需要明确滑轮与支承的连接方式"));
            const auto flip=field(*wheel,"FLI FLIP","off").toLower();
            if (!QStringList{"on","off","yes","no","true","false","1","0"}.contains(flip))
                wheel->issue(QStringLiteral("未识别滑轮翻转设置"));
            // 显式安装角给出轮轴在初始装配中的姿态。回写的轴心标记点可能已按绕向翻转过。
            // 位置取标记点，轴向按安装角独立构造，避免叠加两次翻转。
            Mat spindle=pivot->r;
            if (wheel->fields.contains("AXI_ROT")) {
                const auto a=triple(*wheel,"AXI_ROT",1,u.angle);
                spindle=(Eigen::AngleAxisd(a[0],Vec::UnitZ())*Eigen::AngleAxisd(a[1],Vec::UnitX())*
                         Eigen::AngleAxisd(a[2],Vec::UnitZ())).toRotationMatrix();
            } else if (wheel->variant=="PACKAGED" && logical(flip)) {
                wheel->issue(QStringLiteral("缺少翻转前的轮轴安装角，请核对绕向"));
            }
            const auto side=logical(flip)?-1:1;
            // 展开实例的记忆值是装配后的绝对位姿。它们只能校验标记点，
            // 不能再次平移或翻转轮轴。中心惯量按回写的轮体姿态变换。
            Mat installed=spindle;
            if (side<0) installed=spindle*Eigen::AngleAxisd(std::acos(-1.),Vec::UnitX()).toRotationMatrix();
            for (const auto* key:{"LMEM","INSTANCE_LOCATION"}) if (wheel->fields.contains(key)) {
                const Vec center=triple(*wheel,key,u.length);
                if ((center-pivot->p).norm()>1.e-6+1.e-9*pivot->p.norm())
                    wheel->issue(QStringLiteral("保存的滑轮位置与轴心标记点不符，请核对安装位置"));
            }
            bool oriented=false;
            for (const auto* key:{"OMEM","INSTANCE_ORIENTATION"}) if (wheel->fields.contains(key)) {
                const Vec a=triple(*wheel,key,1,u.angle);
                const Mat placed=(Eigen::AngleAxisd(a[0],Vec::UnitZ())*Eigen::AngleAxisd(a[1],Vec::UnitX())*
                                  Eigen::AngleAxisd(a[2],Vec::UnitZ())).toRotationMatrix();
                if (!placed.col(2).isApprox(side*spindle.col(2),1.e-6) ||
                    (oriented && !placed.isApprox(installed,1.e-6)))
                    wheel->issue(QStringLiteral("保存的滑轮姿态与安装角、绕向不符，请核对轮轴"));
                else { installed=placed; oriented=true; }
            }
            const double outer=quantity(*wheel,"DIA DIAMETER",u.length,"length")/2;
            const double depth=quantity(*profile,"DEP",u.length,"length");
            const double groove=quantity(*profile,"RAD",u.length,"length");
            // 圆底槽容纳该绳径时，使用槽底至绳心的半径。与接触压陷造成的微小半径变化分开记录。
            const double radius=outer-depth+diameter*.5;
            if (!(depth>0 && outer>4*depth && groove>=diameter*.5))
                wheel->issue(QStringLiteral("轮径、槽深或槽底半径不满足绳心定位条件"));
            const double width=quantity(*profile,"WID WIDTH",u.length,"length");
            double angle=0.;
            if (!number(field(*profile,"ANG"),angle,u.angle)) profile->issue(QStringLiteral("缺少轮槽角或角度单位不明"));
            const Sheave section{{outer,width,depth,groove,angle}};
            const bool turning=connection=="rev" || connection=="revolute";
            const bool independent=options.restorePulleyBodies;
            const double materialMu=scalar(*profile,"FRICTION_MU",0,true);
            const double mu=turning && !independent?0.:materialMu;
            const double transition=scalar(*profile,"FRICTION_VT",0,materialMu>0)*u.length/u.time;
            if (!section.valid() || materialMu<0 || (materialMu>0 && !(transition>0.)) || width<diameter ||
                wheel->level==Level::Blocked || profile->level==Level::Blocked) {
                e.issue(QStringLiteral("滑轮 %1 的连接、槽形、尺寸或摩擦参数不完整").arg(shortName(name)));continue;
            }
            const auto identity=chainKey(*wheel);
            int wheelBody=pivot->body;
            const auto label=shortName(wheel->key);
            if (independent && !mountedWheels.contains(identity)) {
                double mass=0.;
                Mat tensor=Mat::Zero();
                if (!section.properties(*wheel,u,installed,mass,tensor)) {
                    wheel->issue(QStringLiteral("轮体质量或惯量无效，可补齐数据后重试或选择理想导向"));
                    e.issue(QStringLiteral("滑轮 %1 的质量或惯量需要确认").arg(label));continue;
                }
                wheelBody=next("bodies");
                auto body=entity(wheelBody,QStringLiteral("滑轮 ")+label);
                body["centerOfMass"]=point(pivot->p);
                body["isCustomMassProps"]=true;
                body["isFixed"]=false;
                body["mass"]=mass;
                body["inertiaConvention"]="tensor";
                body["inertia"]=QJsonArray{tensor(0,0),tensor(1,1),tensor(2,2),tensor(0,1),tensor(0,2),tensor(1,2)};
                add(*wheel,"bodies",body);
                auto joint=entity(next("joints"),label+(turning?QStringLiteral(" 轮轴"):QStringLiteral(" 固定")));
                joint["jointType"]=turning?"Revolute":"Fixed";
                joint["actionBodyId"]=wheelBody;
                joint["baseBodyId"]=pivot->body;
                joint["origin"]=point(pivot->p);
                joint["axis"]=point(side*spindle.col(2));
                add(*wheel,"joints",joint);
                mountedWheels.insert(identity,wheelBody);
            } else if (independent) wheelBody=mountedWheels.value(identity);
            if (independent && wheel->fields.contains("AXI_ROT") && !pivot->r.col(2).isApprox(side*spindle.col(2),1.e-6))
                wheel->notes<<QStringLiteral("绳轮采用安装轴与绕向，原始标记点不作改动");
            used.append(wheel);
            used.append(profile);
            friction|=mu>0;
            shafts.append(pivot->body);
            centers.push_back(vector(pivot->p));axes.push_back(vector(spindle.col(2)));
            radii.push_back(radius);sides.push_back(side);keep.push_back(maintain);
            pulleys.append(QJsonObject{{"bodyId",wheelBody},{"center",point(pivot->p)},
                {"axis",point(spindle.col(2))},{"radius",radius},{"wrapSide",side},{"keepWrap",maintain},
                {"frictionCoeff",mu},{"slipTransitionMmS",transition},{"outerRadius",outer},{"grooveDepth",depth},
                {"name",label}});
            if (!retainedWheels.contains(identity) && !meshBodies.contains(wheelBody)) {
                visual.append(QJsonObject{{"id",visual.size()},{"kind","PULLEY"},{"bodyId",wheelBody},
                    {"center",point(pivot->p)},{"rotation",quaternion(spindle)},{"name",label},
                    {"dimensions",QJsonArray{outer,outer,width}},{"depth",depth},{"rootRadius",groove},
                    {"grooveAngleRad",angle},{"nominalPulley",true},
                    {"ringProfile",field(*wheel,"INE INERTIA").toLower().startsWith("geo")}});
                retainedWheels.insert(identity);
            }
        }
        if (e.level==Level::Blocked || pulleys.size()!=order.size()) continue;
        const auto g=MotionOcc::PulleyPath::compute(vector(first->p),vector(last->p),centers,axes,radii,sides,keep);
        if (!g.error.isEmpty() || !(g.totalLengthMm>1.e-6)) {
            e.issue(QStringLiteral("初始绳路不成立。%1").arg(g.error));
            continue;
        }
        const auto installedKey=installedCableKey(*first,*last,shafts,centers,g.spans);
        if (auto* existing=installedPaths.value(installedKey,nullptr)) {
            const auto reason=QStringLiteral("两条绳路的安装体和切点重合，请确认是否重复定义");
            existing->issue(reason);
            e.issue(reason);
            continue;
        }
        installedPaths.insert(installedKey,&e);
        QStringList detached;
        for (int pi=0;pi<order.size();++pi) if (g.lifted[pi]) detached << shortName(order[pi]);
        if (!detached.isEmpty())
            e.issue(QStringLiteral("初始绳路在 %1 处脱离，请检查轴向、绕向和是否允许脱离").arg(detached.join("、")),false);
        // 在简化模型的各直段上串联轴向柔度，接触弧只计几何绳长。阻尼由用户明确指定。
        double straight=0;
        for (const auto& span:g.spans) straight+=span.length;
        if (!(straight>1.e-6)) {e.issue(QStringLiteral("没有足够的直绳段计算轴向刚度"));continue;}
        const double ea=std::acos(-1.)*diameter*diameter*.25*modulus*multiplier;
        const double stiffness=ea/straight;
        const double freeLength=g.totalLengthMm-preload/stiffness;
        if (!(freeLength>1.e-3 && std::isfinite(stiffness) && stiffness>0. && preload<ea)) {
            e.issue(QStringLiteral("预紧后的自由长或刚度不合理"));continue;
        }
        double lower=freeLength;
        for (const bool terminal:{false,true}) {
            MotionOcc::NativeWinchCurve curve;
            const auto issue=curve.configure(schedule,terminal);
            if (!issue.isEmpty()) e.issue(issue);
            lower+=curve.minimumPayout();
        }
        if (lower<=1.e-3) {e.issue(QStringLiteral("两端最大收绳量之和达到初始自由长度，请核对绳长"));continue;}
        const int id=next("pulleyCables");
        auto o=entity(id,displayName(e,"滑轮拉索",id));
        for (auto it=schedule.constBegin();it!=schedule.constEnd();++it) o[it.key()]=it.value();
        o["bodyIId"]=first->body;o["bodyJId"]=last->body;
        o["localI"]=point(first->p);o["localJ"]=point(last->p);
        o["pulleys"]=pulleys;o["stiffness"]=stiffness;
        o["preloadMode"]="PreloadForce";o["preloadForce"]=preload;
        o["initialSlack"]=0.;o["engagementWidth"]=0.;
        o["damping"]=options.equivalentCableDamping;
        o["visualDiameter"]=diameter;
        o["axialLaw"]="CurrentSpan";
        o["tensionMode"]=friction?"CapstanFriction":"EqualTension";
        o["sourceEquivalent"]=QJsonObject{{"initialLengthMm",g.totalLengthMm},{"freeLengthMm",freeLength},
            {"straightLengthMm",straight},{"axialRigidityN",ea},{"sourceDamping",field(e,"DAM")},{"method","Simplified"}};
        e.issue(QStringLiteral("按绳心半径和等效直段当前长度折算，阻尼按输入值。绳段独立伸长和轮槽接触仍有差异"),false);
        if (!options.restorePulleyBodies)
            e.issue(QStringLiteral("未计轮体质量与惯量，自由转动的滑轮按无摩擦理想导向处理"),false);
        for (auto* item:used) {
            referenced.insert(item);
            if (!item->targets.contains("pulleyCables/"+QString::number(id))) item->bind("pulleyCables",id);
            if (item->type=="CAB_PROFILE" || item->type=="CAB_PULLEY")
                item->issue(QStringLiteral("按轴向、轮槽和绕向建模。摩擦按包角折算，请复核速度过渡与轮面滑移"),false);
        }
        add(e,"pulleyCables",o);
    }
    for (auto* entry:rows) {
        if (entry->type=="CAB_SYSTEM") {
            bool found=false;
            for (const auto* path:paths) found|=nameOf(field(*path,"SYS SYSTEM"))==nameOf(entry->key);
            if (found) entry->notes<<QStringLiteral("按所属系统分别解析绳路");
            else entry->issue(QStringLiteral("该线缆系统没有所属的绳路"));
        }
        if (entry->type=="INSTANCE_VALUE") {
            const auto name=normalized(entry->key.section('.',0,-2));
            for (const auto* part:referenced) if (normalized(part->key)==name) entry->targets=part->targets;
            for (const auto* path:paths) if (normalized(path->key)==name) entry->targets=path->targets;
        }
    }
}
} // namespace MxMotionExt::Migration
