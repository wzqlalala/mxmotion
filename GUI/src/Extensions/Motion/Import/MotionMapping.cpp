#include "MotionMapping_p.h"
#include "Engine/NativeAlgebraicBodies.h"
#include "Engine/NativeMotionFormat.h"
#include "MotionSourceUnits.h"
#include "../Engine/NativeMnfAssets.h"
#include <QJsonDocument>
#include <algorithm>

namespace MxMotionExt::Migration {
namespace {
constexpr double deg=0.017453292519943295769;
}

QString field(const Entry& row, const QString& keys, const QString& fallback)
{
    for (const auto& key:keys.split(' ',QString::SkipEmptyParts)) {
        const auto it=row.fields.constFind(key);
        if (it!=row.fields.cend()) return unquote(it.value());
    }
    return fallback;
}

double scalar(Entry& row, const QString& keys, double fallback, bool required)
{
    QString text=field(row,keys);
    if (text.isEmpty()) {
        if (required) row.issue(QStringLiteral("缺少参数 %1").arg(keys.section(' ',0,0)));
        return fallback;
    }
    double value=0;
    if (!number(text,value)) {
        row.issue(QStringLiteral("参数 %1 无法换算，需确认数值或表达式").arg(keys.section(' ',0,0)));
        return fallback;
    }
    return value;
}

Vec triple(Entry& e, const QString& key, double factor, double angleUnit)
{
    const auto text=field(e,key);
    Vec data=Vec::Zero();
    if (text.isEmpty()) return data;
    auto parts=splitList(text);
    if (parts.size()!=3) {
        e.issue(QStringLiteral("%1 需要三个分量").arg(key.section(' ',0,0)));
        return data;
    }
    for (int i=0;i<3;++i) {
        double d=0;
        if (!number(parts[i],d,angleUnit) || !std::isfinite(d*factor)) {
            e.issue(QStringLiteral("%1 分量无效或单位未解析").arg(key.section(' ',0,0)));
            continue;
        }
        data[i]=d*factor;
    }
    return data;
}

bool logical(const QString& s)
{
    return QStringList{"YES","ON","TRUE","1"}.contains(s.toUpper());
}

QJsonObject point(const Vec& v) {return {{"x",v.x()},{"y",v.y()},{"z",v.z()}};}
QJsonArray values(const Vec& v) {return {v.x(),v.y(),v.z()};}
QJsonObject quaternion(const Mat& r)
{
    const Eigen::Quaterniond q(r);
    return {{"w",q.w()},{"x",q.x()},{"y",q.y()},{"z",q.z()}};
}

QString displayName(const Entry& row, const QString& label, int id)
{
    const auto name=field(row,"NAME",row.sourceLabel.isEmpty()?shortName(row.key):row.sourceLabel);
    bool digits=false;
    name.toLongLong(&digits);
    if (name.isEmpty() || digits) return label+" "+QString::number(id+1);
    return name;
}
QJsonObject entity(int id, const QString& name)
{
    return {{"id",id},{"name",name},{"enabled",true}};
}

int Mapper::next(const QString& group) const
{
    if (group=="vectorForces" || group=="scalarForces" || group=="scalarTorques" ||
        group=="threePointForces" || group=="threePointTorques") {
        int total=0;
        for (const auto& groupName:{"vectorForces","scalarForces","scalarTorques","threePointForces","threePointTorques"}) {
            const auto found=objects.constFind(groupName);
            if (found!=objects.cend()) total+=found->size();
        }
        return total;
    }
    auto it=objects.constFind(group);
    return it==objects.cend()?0:it.value().size();
}

void Mapper::add(Entry& e,const QString& group,QJsonObject item)
{
    const int id=item["id"].toInt(-1);
    objects[group].append(item);
    e.bind(group,id);
}

QString Mapper::reference(const QString& key) const
{
    return normalized(command && key!="0"?modelPath(key,modelName):key);
}

Marker* Mapper::findMarker(Entry& e,const QString& name)
{
    auto it=markers.find(reference(name));
    if (name.isEmpty() || it==markers.end()) {
        e.issue(QStringLiteral("未找到标记点 %1，请检查引用关系").arg(name.left(120)));
        return nullptr;
    }
    return &it.value();
}

bool Mapper::pair(Entry& e, Marker*& i, Marker*& j)
{
    i=findMarker(e,field(e,"I I_MARKER_NAME I_MARKER"));
    j=findMarker(e,field(e,"J J_MARKER_NAME J_MARKER"));
    if (!i || !j) return false;
    if (i->body==j->body) {
        e.issue(QStringLiteral("两端连接在同一部件上，请核对标记点"));
        return false;
    }
    return true;
}

void Mapper::prepare()
{
    modelName=out.model;
    if (out.model.startsWith('.')) out.model.remove(0,1);
    for (auto& row:out.records) {
        if (command && !row.owner.isEmpty() && row.owner.compare(modelName,Qt::CaseInsensitive)) {
            row.notes << QStringLiteral("所属模型未选择");
            if (row.type!="EXTERNAL") row.level=Level::Recorded;
            continue;
        }
        if (row.suppressed) {
            row.notes << QStringLiteral("已按源端状态停用，未生成仿真对象");
            continue;
        }
        rows << &row;
        if (row.type=="UNITS") u.apply(row);
    }
    if (!u.angle && !command) u.angle=1;
    if (!command && (!u.defined || (u.consistency>0 && !u.length && !u.mass && !u.force && !u.time))) {
        out.unitConsistency=u.defined?u.consistency:1.;
        const auto choices=unitChoices(out.unitConsistency);
        for (const auto& item:choices) if (item.key==options.sourceUnitChoice) {
            u.length=item.length;u.mass=item.mass;u.time=item.time;u.force=item.force;
            u.defined=true;
            out.sourceUnitChoice=item.key;
            out.warnings<<QStringLiteral("源文件未完整指定单位。已按所选的 %1 导入，角度为弧度").arg(item.title);
        }
        if (out.sourceUnitChoice.isEmpty()) {
            out.errors<<(choices.isEmpty()?QStringLiteral("现有预设无法匹配单位一致性系数，请在求解文件中补充完整单位制"):
                         options.sourceUnitChoice.isEmpty()?QStringLiteral("未指定完整单位制，请选择与原模型相符的长度、质量、时间和力单位"):
                         QStringLiteral("所选单位与源模型的一致性系数不符，请重新选择"));
        }
    } else if (!u.defined || !u.length || !u.mass || !u.force || !u.time || !u.angle) {
        out.errors<<QStringLiteral("源单位制不完整，请明确质量、长度、力、时间和角度后导出");
    } else if (u.consistency && !closeScale(u.consistency,1000.*u.force*u.time*u.time/(u.mass*u.length))) {
        out.errors<<QStringLiteral("单位一致性系数与声明的力、时间、长度及质量单位不匹配");
    }
    if (!out.errors.isEmpty()) return;
    resolveDesign();
    resolveConstants();
    resolveSignals();
    for (Entry* p:rows) {
        auto& e=*p;
        if (e.type=="MATERIAL") {
            checkFields(e,"MATERIAL_NAME NAME ADAMS_ID DENSITY YOUNGS_MODULUS POISSONS_RATIO COMMENTS");
            const auto key=reference(field(e,"NAME",e.key));
            static const QRegularExpression densityUnits(
                R"(^\(\s*([0-9.eE+\-]+)\s*\((kg|gram|g)/(meter|mm|cm|m)\*\*3\)\s*\)$)",
                QRegularExpression::CaseInsensitiveOption);
            const auto den=densityUnits.match(field(e,"DENSITY"));
            if (den.hasMatch()) {
                double rho=0;
                if (!number(den.captured(1),rho)) e.issue(QStringLiteral("材料密度无法转换"));
                const double mass=den.captured(2).toLower()=="kg"?1:.001;
                const auto lengthUnit=den.captured(3).toLower();
                const double length=lengthUnit=="mm"?1:lengthUnit=="cm"?10:1000;
                densities[key]=rho*mass/std::pow(length,3);
            } else densities[key]=scalar(e,"DENSITY")*u.density();
            e.notes << QStringLiteral("材料密度用于质量换算，弹性属性保留在记录中");
        }
    }
}

Frame Mapper::frame(Entry& e,const Frame& parent)
{
    Frame origin=parent,attitude=parent;
    // 位置和姿态可各自指向不同的参考系。只取已经解析的部件或标记点，不求值脚本。
    auto component=[&](const QString& fields,const QString& type,Frame& referenceFrame,double factor,double angle) {
        static const QRegularExpression expression(R"(^\(\s*(LOC|ORI)_RELATIVE_TO\(\s*\{([^{}]+)\}\s*,\s*([^()]+)\)\s*\)$)",
                                                   QRegularExpression::CaseInsensitiveOption);
        auto data=field(e,fields);
        if (data.startsWith("(eval(",Qt::CaseInsensitive) && data.endsWith("))"))
            data=data.mid(5,data.size()-6);
        const auto matched=expression.match(data);
        if (!command || !matched.hasMatch() || matched.captured(1).toUpper()!=type)
            return triple(e,fields,factor,angle);
        const auto key=reference(matched.captured(3));
        if (parts.contains(key)) referenceFrame=parts.value(key);
        else if (markers.contains(key)) referenceFrame=markers.value(key);
        else e.issue(QStringLiteral("相对位姿的参考对象不存在或尚未定义"));
        Entry values;
        values.fields[type]=matched.captured(2);
        const auto result=triple(values,type,factor,angle);
        if (values.level==Level::Blocked) e.issue(QStringLiteral("相对位姿的分量无效"));
        e.dependsOn<<key;
        if (!e.notes.contains(QStringLiteral("相对位姿按初始装配状态转换")))
            e.issue(QStringLiteral("相对位姿按初始装配状态转换"),false);
        return result;
    };
    const Vec p=component("LOCATION QP QG","LOC",origin,u.length,0.);
    const Vec a=component("ORIENTATION REULER","ORI",attitude,1.,u.angle);
    Mat R=(Eigen::AngleAxisd(a[0],Vec::UnitZ())*Eigen::AngleAxisd(a[1],Vec::UnitX())*
           Eigen::AngleAxisd(a[2],Vec::UnitZ())).toRotationMatrix();
    if (e.fields.contains("ZP") || e.fields.contains("XP")) {
        Vec z=triple(e,"ZP",u.length)-p;
        Vec x=triple(e,"XP",u.length)-p;
        if (!e.fields.contains("ZP") || z.norm()<1e-10 || e.fields.contains("REULER")) {
            e.issue(QStringLiteral("参考方向缺失或冲突"));
        } else {
            z.normalize();
            if (!e.fields.contains("XP")) {
                x=std::abs(z.x())<.99?Vec::UnitX():Vec::UnitY();
                e.issue(QStringLiteral("未给出参考横轴，需复核绕轴方向"),false);
            }
            x-=z.dot(x)*z;
            if (x.norm()<1e-10) e.issue(QStringLiteral("参考横轴与主轴共线"));
            else {R.col(0)=x.normalized();R.col(1)=z.cross(R.col(0));R.col(2)=z;}
        }
    }
    return {origin.p+origin.r*p,attitude.r*R};
}

void Mapper::collectParts()
{
    if (command) {
        Part fixed;
        fixed.id=0;fixed.key=modelName+".ground";
        parts.insert(normalized(fixed.key),fixed);
    }
    for (auto* p:rows) {
        auto& e=*p;
        if (e.type=="FLEX_BODY") {modalPart(e);continue;}
        if (e.type!="PART") continue;
        checkFlags(e,"GROUND");
        checkFields(e,"PART_NAME ADAMS_ID LOCATION ORIENTATION MASS CM IM IP REULER QG ZG XG MATERIAL NAME COMMENTS "
                      "VX VY VZ WX WY WZ VM WM");
        const auto key=normalized(e.key);
        if (key.isEmpty() || parts.contains(key)) {
            e.issue(QStringLiteral("部件缺少唯一标识，无法区分引用"));
            continue;
        }
        Part part;
        part.key=e.key;
        part.id=parts.size();
        part.definition=&e;
        if (!command) {
            part.mass=&e;
            for (const auto* key:{"VX","VY","VZ","WX","WY","WZ","VM","WM"})
                if (e.fields.contains(key)) part.velocity=&e;
        }
        Frame parent;
        if (command && !e.context.isEmpty()) {
            const auto it=parts.constFind(reference(e.context));
            if (it==parts.cend()) e.issue(QStringLiteral("未找到部件的建模参考系"));
            else parent=it.value();
        }
        if (e.fields.contains("ZG")) {e.fields["ZP"]=e.fields.take("ZG");}
        if (e.fields.contains("XG")) {e.fields["XP"]=e.fields.take("XG");}
        static_cast<Frame&>(part)=frame(e,parent);
        parts.insert(key,part);
    }
    for (auto* p:rows) {
        auto& e=*p;
        if (e.type!="MASS" && e.type!="VELOCITY") continue;
        auto it=parts.find(normalized(e.key));
        if (it==parts.end()) {e.issue(QStringLiteral("未找到对应刚体"));continue;}
        if (e.type=="MASS") {
            checkFields(e,"PART_NAME MASS CENTER_OF_MASS_MARKER INERTIA_MARKER IXX IYY IZZ IXY IZX IXZ IYZ MATERIAL_TYPE DENSITY COMMENTS");
            it->mass=&e;
        } else {
            checkFields(e,"PART_NAME VX VY VZ WX WY WZ VM WM NO_VX NO_VY NO_VZ NO_WX NO_WY NO_WZ");
            it->velocity=&e;
        }
    }
}

void Mapper::collectMarkers()
{
    for (auto* p:rows) {
        auto& e=*p;
        if (e.type=="FLOATING" || (e.type=="MARKER" && e.flags.contains("FLOATING"))) {
            checkFlags(e,"FLOATING");
            checkFields(e,"PART FLOATING_MARKER_NAME ADAMS_ID NAME COMMENTS");
            const auto owner=command?normalized(e.key.section('.',0,-2)):reference(field(e,"PART"));
            const auto key=reference(e.key);
            if (!parts.contains(owner) || key.isEmpty() || markers.contains(key) || floating.contains(key)) {
                e.issue(QStringLiteral("浮动标记点所属运动体不明或标记点重名"));continue;
            }
            floating[key]=qMakePair(parts.value(owner).id,&e);
            e.notes<<QStringLiteral("浮动受力点跟随作用点，反力传给所属运动体");
            continue;
        }
        if (e.type!="MARKER") continue;
        checkFields(e,"MARKER_NAME ADAMS_ID LOCATION ORIENTATION PART QP REULER ZP XP NAME RELATIVE_TO COMMENTS FLEX_BODY NODE_ID");
        checkFlags(e,{});
        const auto key=reference(e.key);
        if (e.fields.contains("PART") && e.fields.contains("FLEX_BODY")) {
            e.issue(QStringLiteral("标记点不能同时属于刚体和柔性体"));continue;
        }
        const auto owner=command?normalized(e.key.section('.',0,-2)):
            e.fields.contains("FLEX_BODY")?"flex/"+normalized(field(e,"FLEX_BODY")):reference(field(e,"PART"));
        if (!parts.contains(owner)) {
            e.issue(QStringLiteral("标记点没有对应部件，请检查归属"));
            continue;
        }
        if (key.isEmpty() || markers.contains(key) || floating.contains(key)) {
            e.issue(QStringLiteral("标记点未命名或重复创建"));
            continue;
        }
        const auto& body=parts[owner];
        Frame parent=body;
        if (command) {
            const auto ctx=reference(field(e,"RELATIVE_TO",e.context));
            if (parts.contains(ctx)) parent=parts[ctx];
            else if (markers.contains(ctx)) parent=markers[ctx];
            else e.issue(QStringLiteral("标记点参考系无法定位"));
        }
        Marker mark;
        static_cast<Frame&>(mark)=frame(e,parent);
        mark.body=body.id;
        if (modalParts.contains(body.id)) modalMarker(e,body,mark);
        else if (e.fields.contains("NODE_ID")) e.issue(QStringLiteral("节点标记必须属于柔性体"));
        mark.id=next("markers");
        mark.name=displayName(e,"标记点",mark.id);
        auto o=entity(mark.id,mark.name);
        // 主版运动体静止姿态与世界系重合，标记点按初始世界位姿输入。
        o["bodyId"]=mark.body;
        if (mark.modalNode>0) o["mnfNodeId"]=mark.modalNode;
        o["localPosition"]=point(mark.p);
        o["localRotation"]=quaternion(mark.r);
        o["visible"]=false;
        o["size"]=6;
        add(e,"markers",o);
        markers.insert(key,mark);
    }
}

void Mapper::collectGeometry()
{
    for (auto* p:rows) {
        auto& e=*p;
        if (e.type!="GRAPHICS") continue;
        static const QRegularExpression unitLength(R"(^\(([0-9.eE+\-]+)(mm|cm|meter|m)\)$)",QRegularExpression::CaseInsensitiveOption);
        for (const auto& k:QStringList{"WIDTH","DEPTH","LENGTH","RADIUS","X_SCALE_FACTOR","Y_SCALE_FACTOR","Z_SCALE_FACTOR"}) {
            const auto magnitude=unitLength.match(field(e,k));
            if (!magnitude.hasMatch()) continue;
            double value=0;
            if (!number(magnitude.captured(1),value)) {e.issue(QStringLiteral("长度值无效"));continue;}
            const auto length=magnitude.captured(2).toLower();
            e.fields[k]=QString::number(value*(length=="mm"?1:length=="cm"?10:1000)/u.length,'g',17);
        }
        Shape shape;
        shape.source=&e;
        shape.kind=e.variant.isEmpty()?e.flags.value(0):e.variant;
        if (shape.kind=="LINK") {
            // 两端同体是连杆几何的必要条件，与力元两端的规则相反。
            const auto* i=findMarker(e,field(e,"I_MARKER I"));
            const auto* j=findMarker(e,field(e,"J_MARKER J"));
            if (!i || !j) continue;
            Vec x=j->p-i->p;
            Vec y=i->r.col(2).cross(x);
            if (i->body!=j->body || x.norm()<1e-9 || y.norm()<1e-9) {
                e.issue(QStringLiteral("连杆端点不在同一部件上，或方向无法确定"));
                continue;
            }
            shape.body=i->body;
            shape.size=Vec(x.norm(),u.length*scalar(e,"WIDTH"),u.length*scalar(e,"DEPTH"));
            shape.frame.p=(i->p+j->p)/2;
            shape.frame.r.col(0)=x.normalized();
            shape.frame.r.col(1)=y.normalized();
            shape.frame.r.col(2)=shape.frame.r.col(0).cross(shape.frame.r.col(1));
            checkFields(e,"LINK_NAME I_MARKER J_MARKER WIDTH DEPTH ADAMS_ID I J NAME COMMENTS");
        } else if (shape.kind=="BOX" || shape.kind=="CYLINDER" || shape.kind=="ELLIPSOID" ||
                   shape.kind=="SPHERE" || shape.kind=="BLOCK") {
            auto* marker=findMarker(e,field(e,"CM CENTER_MARKER CORNER COR CORNER_MARKER"));
            if (!marker) continue;
            shape.frame=*marker;
            shape.body=marker->body;
            if (shape.kind=="BOX" || shape.kind=="BLOCK") {
                shape.kind="BOX";
                if (e.fields.contains("DIAG_CORNER_COORDS"))
                    shape.size=triple(e,"DIAG_CORNER_COORDS",u.length);
                else shape.size=Vec(scalar(e,"X"),scalar(e,"Y"),scalar(e,"Z"))*u.length;
                shape.frame.p+=shape.frame.r*shape.size*.5;
                shape.size=shape.size.cwiseAbs();
                checkFields(e,"BLOCK_NAME BOX_NAME CORNER COR CORNER_MARKER X Y Z DIAG_CORNER_COORDS ADAMS_ID NAME COMMENTS");
            } else if (shape.kind=="CYLINDER") {
                const double radius=scalar(e,"RADIUS")*u.length;
                const double length=scalar(e,"LENGTH")*u.length;
                shape.size=Vec(radius,radius,std::abs(length));
                shape.frame.p+=shape.frame.r.col(2)*length*.5;
                checkFields(e,"CYLINDER_NAME CENTER_MARKER CM LENGTH RADIUS ADAMS_ID NAME COMMENTS SIDES SEG "
                              "SEGMENT_COUNT_FOR_CIRCLE ANGLE_EXTENT RANGLE SEGMENT_COUNT_FOR_ENDS SIDE_COUNT_FOR_BODY");
                const double circle=2.*std::acos(-1.);
                double sweep=circle;
                if (e.fields.contains("ANGLE_EXTENT") && e.fields.contains("RANGLE")) {
                    e.issue("圆柱张角重复定义，请保留一项");continue;
                }
                if ((e.fields.contains("ANGLE_EXTENT") || e.fields.contains("RANGLE")) &&
                    (!number(field(e,"ANGLE_EXTENT RANGLE"),sweep,command?u.angle:1.) ||
                    std::abs(sweep)>circle+1.e-8 || std::abs(sweep)<1.e-7)) {
                    e.issue(QStringLiteral("圆柱张角应大于零且不超过一周，正负号表示绕向"));continue;
                }
                if (std::abs(sweep)<circle-1.e-8) {
                    shape.kind="CYLINDER_SECTOR";
                    shape.sweep=sweep;
                }
                if (e.fields.contains("SIDE_COUNT_FOR_BODY") || e.fields.contains("SEGMENT_COUNT_FOR_ENDS") || e.fields.contains("SEG"))
                    e.notes << QStringLiteral("圆柱使用实体曲面，显示分段由当前视图控制");
            } else {
                // 椭球按三轴直径给出，显示实体、质量和解析接触都使用半轴。
                if (e.fields.contains("RADIUS")) {
                    if (e.fields.contains("XSCALE") || e.fields.contains("X_SCALE_FACTOR") || e.fields.contains("XS") ||
                        e.fields.contains("YSCALE") || e.fields.contains("Y_SCALE_FACTOR") || e.fields.contains("YS") ||
                        e.fields.contains("ZSCALE") || e.fields.contains("Z_SCALE_FACTOR") || e.fields.contains("ZS")) {
                        e.issue(QStringLiteral("半径与直径同时给出，请保留一种几何定义"));
                        continue;
                    }
                    shape.size=Vec::Constant(u.length*scalar(e,"RADIUS",0.,true));
                } else {
                    shape.size=Vec(scalar(e,"XSCALE XS X_SCALE_FACTOR",0.,true),scalar(e,"YSCALE YS Y_SCALE_FACTOR",0.,true),
                                   scalar(e,"ZSCALE ZS Z_SCALE_FACTOR",0.,true))*(.5*u.length);
                }
                if (shape.size.isApprox(Vec::Constant(shape.size.x()),1e-10)) shape.kind="SPHERE";
                checkFields(e,"ELLIPSOID_NAME SPHERE_NAME CENTER_MARKER CM RADIUS XS YS ZS XSCALE YSCALE ZSCALE X_SCALE_FACTOR Y_SCALE_FACTOR Z_SCALE_FACTOR ADAMS_ID NAME COMMENTS");
            }
        } else {
            e.issue(QStringLiteral("外形仅留存源记录，请核对是否需要补充实体"),false);
            continue;
        }
        if (!shape.size.allFinite() || shape.size.minCoeff()<=0) {
            e.issue(QStringLiteral("几何尺寸不完整，请补齐参数"));
            continue;
        }
        const auto key=reference(e.key);
        if (key.isEmpty() || shapes.contains(key)) {
            e.issue(QStringLiteral("几何对象名称缺失或重复"));
            continue;
        }
        partShapes[shape.body] << key;
        shapes.insert(key,shape);
        const int id=visual.size();
        visual.append(QJsonObject{{"id",id},{"name",displayName(e,"外形",id)},{"bodyId",shape.body},
                                  {"kind",shape.kind},{"center",point(shape.frame.p)},
                                  {"rotation",quaternion(shape.frame.r)},{"dimensions",values(shape.size)}});
        if (shape.kind=="CYLINDER_SECTOR") {
            auto item=visual.at(id).toObject();
            item["sweepRad"]=shape.sweep;
            visual[id]=item;
        }
        e.bind("shapes",id);
    }
}

bool Mapper::shapeProperties(Part& body,double density,Vec& cm,double& mass,Mat& inertia)
{
    // 只对能唯一确定有效体积、质量密度和姿态的单独实体求质量属性。
    const auto group=partShapes.value(body.id);
    if (group.size()!=1 || !(density>0)) return false;
    auto& shape=shapes[group.front()];
    if (shape.kind=="STEP") return false;
    const double x=shape.size[0],y=shape.size[1],z=shape.size[2];
    Vec diag=Vec::Zero();
    if (shape.kind=="LINK") {
        // 2024.1 的标准连杆两端各有十条直边。逐边积分截面，不用圆弧近似。
        QVector<Eigen::Vector2d> corners;
        for (int side:{1,-1}) {
            for (int i=0;i<=10;++i) {
                const double angle=(i*18+(side>0?-90:90))*deg;
                corners.append(Eigen::Vector2d(side*x/2+y/2*std::cos(angle),y/2*std::sin(angle)));
            }
        }
        double area=0,ix=0,iy=0;
        for (int i=0;i<corners.size();++i) {
            const auto& a=corners[i]; const auto& b=corners[(i+1)%corners.size()];
            const double d=a.x()*b.y()-a.y()*b.x();
            area+=d*.5;
            ix+=d*(a.y()*a.y()+a.y()*b.y()+b.y()*b.y())/12;
            iy+=d*(a.x()*a.x()+a.x()*b.x()+b.x()*b.x())/12;
        }
        mass=area*z*density;
        diag=Vec(ix/area+z*z/12,iy/area+z*z/12,(ix+iy)/area)*mass;
    } else if (shape.kind=="BOX") {
        mass=x*y*z*density;
        diag=Vec(y*y+z*z,x*x+z*z,x*x+y*y)*(mass/12);
    } else if (shape.kind=="CYLINDER_SECTOR") {
        // 以扇区角平分线为局部 X，沿截面积分并将二次矩移至扇区质心。
        const double angle=std::abs(shape.sweep),q=std::sin(angle)/angle;
        const double offset=4.*x*std::sin(.5*angle)/(3.*angle);
        const double xx=x*x*(1.+q)/4.-offset*offset,yy=x*x*(1.-q)/4.;
        const Mat bisector=shape.frame.r*Eigen::AngleAxisd(.5*shape.sweep,Vec::UnitZ()).toRotationMatrix();
        mass=.5*angle*x*x*z*density;
        cm=shape.frame.p+offset*bisector.col(0);
        diag=Vec(yy+z*z/12.,xx+z*z/12.,xx+yy)*mass;
        inertia=bisector*diag.asDiagonal()*bisector.transpose();
        shape.source->issue(QStringLiteral("按圆柱扇区与密度计算质量、质心和转动惯量"),false);
        return diag.minCoeff()>0.;
    } else if (shape.kind=="CYLINDER") {
        mass=std::acos(-1.)*x*x*z*density;
        diag=Vec((3*x*x+z*z)/12,(3*x*x+z*z)/12,x*x/2)*mass;
    } else {
        mass=4*std::acos(-1.)*x*y*z*density/3;
        diag=Vec(y*y+z*z,x*x+z*z,x*x+y*y)*(mass/5);
    }
    cm=shape.frame.p;
    inertia=shape.frame.r*diag.asDiagonal()*shape.frame.r.transpose();
    shape.source->issue(QStringLiteral("按几何和密度重算质量属性，请对照源端惯量"),false);
    return true;
}

void Mapper::buildBodies()
{
    QVector<Part*> byId(parts.size());
    for (auto& part:parts) byId[part.id]=&part;
    for (auto* part:byId) {
        auto* def=part->definition;
        auto* props=part->mass;
        const bool fixed=(!def || def->flags.contains("GROUND"));
        const QString name=fixed?QStringLiteral("地面"):displayName(*def,"部件",part->id-1);
        auto o=entity(part->id,name);
        o["isFixed"]=fixed;
        o["isCustomMassProps"]=true;
        Vec center=part->p;
        Frame cmFrame=*part;
        double mass=0;
        Mat inertia=Mat::Zero();
        if (modalParts.contains(part->id)) {
            const auto& modal=modalParts[part->id];
            mass=modal.mass;
            center=modal.center;
            inertia=modal.inertia;
        } else if (!fixed) {
            if (!props) {def->issue(QStringLiteral("缺少质量属性，无法确定该部件的动力学行为"));continue;}
            auto& e=*props;
            const bool support=!command && !e.fields.contains("MATERIAL") && !e.fields.contains("IM");
            if (!e.fields.contains("MASS") && !support) {
                const auto mat=reference(field(e,"MATERIAL_TYPE MATERIAL"));
                const double rho=e.fields.contains("DENSITY")?scalar(e,"DENSITY")*u.density():densities.value(mat);
                if (!shapeProperties(*part,rho,center,mass,inertia)) {
                    e.issue(QStringLiteral("需要质量和惯量，或单一实体及有效的材料密度"));
                    continue;
                }
            } else {
                mass=scalar(e,"MASS",0,!support)*u.mass;
                const QString cm=field(e,"CM CENTER_OF_MASS_MARKER");
                Frame centroid=*part;
                if (!cm.isEmpty()) {
                    const auto* m=findMarker(e,cm);
                    if (!m || m->body!=part->id) {
                        e.issue(QStringLiteral("质心标记点不属于该部件"));
                        continue;
                    }
                    centroid=*m;
                }
                center=centroid.p;
                cmFrame=centroid;
                Frame basis=centroid;
                const QString im=field(e,"IM INERTIA_MARKER");
                if (!im.isEmpty()) {
                    const auto* mk=findMarker(e,im);
                    if (!mk || mk->body!=part->id) {
                        e.issue(QStringLiteral("惯量参考点不属于该部件"));
                        continue;
                    }
                    basis=*mk;
                }
                double ip[6]={};
                if (command) {
                    const QStringList names{"IXX","IYY","IZZ","IXY","IZX IXZ","IYZ"};
                    for (int i=0;i<6;++i) ip[i]=scalar(e,names[i],0,i<3);
                } else if (e.fields.contains("IP") || !support) {
                    const auto items=splitList(field(e,"IP"));
                    if (items.size()!=3 && items.size()!=6) {
                        e.issue(QStringLiteral("惯量必须包含三个主项或全部六个分量"));
                        continue;
                    }
                    for (int i=0;i<items.size();++i)
                        if (!number(items[i],ip[i])) e.issue(QStringLiteral("惯量分量无法读取"));
                }
                // 源端给出正的惯性积。先转为惯量张量，再旋转到初始世界系并移回质心。
                Mat local;
                local << ip[0],-ip[3],-ip[4],-ip[3],ip[1],-ip[5],-ip[4],-ip[5],ip[2];
                const Vec d=basis.p-center;
                inertia=(u.mass*u.length*u.length)*basis.r*local*basis.r.transpose()
                    -mass*(d.squaredNorm()*Mat::Identity()-d*d.transpose());
            }
            // 求解数据允许无质量导向件，也允许有质量但无转动惯量的随动件。
            // 暂保留真实的零值。装配和驱动就绪后统一检验受约束子空间。
            if (support && mass>=0. && std::isfinite(mass) && center.allFinite() && inertia.isZero(0.)) {
                o["constraintOnlyInertia"]=true;
                e.notes<<QStringLiteral("保留原有零惯量，使用装配约束确定运动");
            } else if (!inertia.allFinite() || !center.allFinite() || !std::isfinite(mass) || mass<=0 ||
                Eigen::SelfAdjointEigenSolver<Mat>(inertia,Eigen::EigenvaluesOnly).eigenvalues().minCoeff()<=0) {
                e.issue(QStringLiteral("质量或质心惯量无效，请检查单位、参考点和惯性积"));
                continue;
            }
        }
        o["mass"]=mass;
        o["centerOfMass"]=point(center);
        o["inertiaConvention"]="tensor";
        o["inertia"]=QJsonArray{inertia(0,0),inertia(1,1),inertia(2,2),inertia(0,1),inertia(0,2),inertia(1,2)};
        if (part->velocity) {
            auto& v=*part->velocity;
            const Vec vel(scalar(v,"VX"),scalar(v,"VY"),scalar(v,"VZ"));
            Vec omega;
            int linearInputs=0,angularInputs=0;
            for (int n=0;n<3;++n) {
                const QString vKey="V"+QString("XYZ").mid(n,1),wKey="W"+QString("XYZ").mid(n,1);
                if (v.fields.contains(vKey)) ++linearInputs;
                if (v.fields.contains(wKey)) ++angularInputs;
                for (const auto& name:{vKey,wKey})
                    if (v.fields.contains("NO_"+name))
                        v.issue(QStringLiteral("源端取消了指定初速分量，不能等同于零速度"));
                if (!number(field(v,wKey,"0"),omega[n],command?u.angle:1.))
                    v.issue(QStringLiteral("初始角速度分量或角度单位无效"));
            }
            Frame vm;
            Frame wm=cmFrame;
            wm.p=center;
            auto resolve=[&](const QString& key,Frame& target) {
                if (!v.fields.contains(key)) return;
                auto ref=field(v,key);
                if (command && !ref.startsWith('.')) ref=modelPath(ref,part->key);
                auto* marker=findMarker(v,ref);
                if (marker) target=*marker;
            };
            resolve("VM",vm);resolve("WM",wm);
            omega=(wm.r*omega/u.time).eval();
            const Vec initial=vm.r*vel*(u.length/u.time)+omega.cross(center-wm.p);
            if (linearInputs || angularInputs) {
                o["initialVelocity"]=point(initial);
                o["initialAngularVelocity"]=point(omega/deg);
                if ((linearInputs && linearInputs!=3) || (angularInputs && angularInputs!=3))
                    v.issue(QStringLiteral("只指定了部分初速度，需复核约束装配对剩余分量的影响"),false);
            } else v.notes << QStringLiteral("仅指定初速度标架，没有施加速度分量");
            if (part->velocity!=def) v.bind("bodies",part->id);
        }
        if (part->startRate && !fixed) {
            if (part->velocity && (o.contains("initialVelocity") || o.contains("initialAngularVelocity")))
                part->velocity->issue(QStringLiteral("运动副已指定初速度，请复核部件初速与约束方向是否一致"),false);
            o["initialVelocity"]=point(part->startVelocity+part->startSpin.cross(center));
            o["initialAngularVelocity"]=point(part->startSpin/deg);
        }
        if (props && props!=def) props->bind("bodies",part->id);
        if (def) add(*def,"bodies",o);
        else objects["bodies"].append(o);
    }
    if (parts.isEmpty() || (command && parts.size()==1))
        out.errors << QStringLiteral("没有可导入的运动体，请检查模型范围");
}

void Mapper::request(Entry& e)
{
    const auto type=field(e,"OUTPUT_TYPE",e.flags.value(0)).toUpper();
    const auto left=reference(field(e,"I I_MARKER_NAME"));
    const auto right=reference(field(e,"J J_MARKER_NAME"));
    const auto axes=reference(field(e,"RM R R_MARKER_NAME"));
    const QString name=field(e,"C COMMENT",displayName(e,"结果请求",requested.size()));
    const auto variable=type=="D" || type=="DISPLACEMENT"?QString("Position"):
        type=="V" || type=="VELOCITY"?QString("Velocity"):
        type=="A" || type=="ACCELERATION"?QString("Acceleration"):QString{};
    const auto here=markers.constFind(left);
    const auto origin=[&](const QString& key,bool requireOrigin) {
        if (key.isEmpty() || key=="0") return true;
        auto mark=markers.constFind(key);
        if (mark==markers.cend()) return false;
        for (const auto& part:parts) {
            if (part.id!=mark->body) continue;
            return (!part.definition || part.definition->flags.contains("GROUND")) &&
                (!requireOrigin || mark->p.norm()<1.e-9) && mark->r.isApprox(Mat::Identity(),1.e-9);
        }
        return false;
    };
    QJsonArray components,columns;
    const int before=curves.size();
    const int requestId=field(e,"ADAMS_ID",e.key).toInt();
    auto column=[&](const QString& key,int target,const QString& measure,int index,
                    int slot,const QString& unit,double sign,QString label,const QString& end) {
        // 同名的多个请求和重复分量均保留独立列，原生曲线、比对和导出共用同一名称。
        if (curveNames.contains(label)) {
            const auto& items=objects.value(key);
            const auto title=target>=0 && target<items.size()?items.at(target)["name"].toString():QString{};
            const auto stem=title.isEmpty()?label:label+" · "+title;
            label=stem;
            if (curveNames.contains(label)) label=stem+QStringLiteral(" · 分量 %1").arg(slot);
            if (curveNames.contains(label)) label+=QStringLiteral(" · 请求 %1").arg(requested.size()+1);
            while (curveNames.contains(label)) label+="′";
        }
        curveNames.insert(label);
        columns.append(QJsonObject{{"sourceType",key},{"sourceId",target},{"variable",measure},{"component",index},
            {"slot",slot},{"unit",unit},{"factor",sign},{"label",label},{"end",end},{"frame","world"}});
        // 只有无需改号或换算的通道才能直接交给原生曲线。其余按端点在对照表中转换。
        if (sign==1. && key!="plantOutputs") {
            const int id=curves.size();
            curves.append(QJsonObject{{"id",id},{"name",label},{"sourceType",key},{"sourceId",target},
                          {"variable",measure},{"component",index},{"visible",true}});
            e.bind("curveRequests",id);
        }
    };
    const auto base=displayName(e,QStringLiteral("测量"),requested.size());
    if (!variable.isEmpty() && here!=markers.cend() && origin(right,variable=="Position") && origin(axes,false) &&
        !e.fields.contains("MOTION_RFRAME") && !e.fields.contains("RF")) {
        const auto label=variable=="Position"?QStringLiteral("位置"):variable=="Velocity"?QStringLiteral("速度"):QStringLiteral("加速度");
        const auto unit=variable=="Position"?"mm":variable=="Velocity"?"mm/s":"mm/s²";
        for (int n=0;n<3;++n)
            column("markers",here->id,variable,n,n+2,unit,1.,base+" · "+label+" "+"XYZ"[n],"I");
        if (variable!="Position") {
            const auto angular=variable=="Velocity"?"AngularVelocity":"AngularAcceleration";
            for (int n=0;n<3;++n)
                column("markers",here->id,angular,n,n+6,variable=="Velocity"?"°/s":"°/s²",1.,
                       base+" · 角"+label+" "+"XYZ"[n],"I");
        } else e.issue(QStringLiteral("已映射平动分量。姿态角采用不同定义，不能将旋转向量直接替换为欧拉角"),false);
    }
    if (columns.isEmpty() && !variable.isEmpty() && here!=markers.cend() &&
        !e.fields.contains("MOTION_RFRAME") && !e.fields.contains("RF") &&
        (right=="0" || right.isEmpty() || markers.contains(right)) && (axes=="0" || axes.isEmpty() || markers.contains(axes))) {
        const bool pos=variable=="Position",velocity=variable=="Velocity";
        const auto args="("+left+","+(right.isEmpty()?QString("0"):right)+","+(axes.isEmpty()?QString("0"):axes)+")";
        for (int n=0;n<(pos?3:6);++n) {
            const bool turn=n>=3;
            const QString prefix=pos?"D":velocity?(turn?"W":"V"):(turn?"WDT":"ACC");
            const auto axis=QStringLiteral("XYZ").mid(n%3,1);
            const auto label=base+" · "+(turn?QString("角"):QString())+(pos?"位移":velocity?"速度":"加速度")+" "+axis;
            const auto id=motionOutput(e,prefix+axis+args,label);
            if (id<0) continue;
            column("plantOutputs",id,"Value",0,n+(turn?3:2),objects["plantOutputs"].at(id)["unit"].toString(),
                   1.,label,"I");
        }
        if (pos && !columns.isEmpty()) e.issue("已对应相对位移，源端欧拉角暂不参加相对位姿对照",false);
    }
    if ((type=="F" || type=="FORCE") && (here!=markers.cend() || floating.contains(left)) && origin(axes,false) &&
        !e.fields.contains("MOTION_RFRAME") && !e.fields.contains("RF")) {
        // 同一受力点允许多个连接。只有端点能唯一确定元件时，才建立结果对照。
        const auto other=markers.constFind(right);
        QString group,end;
        int target=-1,matches=0;
        if (here!=markers.cend()) for (const auto& family:{"matrixFields","vectorForces"}) {
            for (const auto& element:objects.value(family)) {
                if (!element.contains("markerIId") || !element.contains("markerJId") ||
                    (QString::fromLatin1(family)=="vectorForces" && element["loadType"]!="Bushing")) continue;
                const int a=element["markerIId"].toInt(-1),b=element["markerJId"].toInt(-1);
                if (a!=here->id && b!=here->id) continue;
                if (!right.isEmpty() && right!="0" && (other==markers.cend() || other->id!=(a==here->id?b:a))) continue;
                ++matches;group=family;target=element["id"].toInt(-1);end=a==here->id?"I":"J";
            }
        }
        for (const auto& sense:{true,false}) {
            auto moving=floating.constFind(sense?right:left);
            auto fixed=markers.constFind(sense?left:right);
            if (moving==floating.cend() || fixed==markers.cend()) continue;
            for (const auto& load:objects.value("markerLoads")) {
                const int id=load["id"].toInt(-1);
                if (load["markerIId"]==fixed->id && moving.value().second->targets.contains("markerLoads/"+QString::number(id))) {
                    ++matches;group="markerLoads";target=id;end=sense?"I":"J";
                }
            }
        }
        if (matches==1 && target>=0) {
            for (int n=0;n<3;++n) {
                column(group,target,"Force"+end,n,n+2,"N",1.,base+" · 力 "+"XYZ"[n],end);
                column(group,target,"Torque"+end,n,n+6,"N·mm",1.,base+" · 力矩 "+"XYZ"[n],end);
            }
        } else if (matches>1) e.issue(QStringLiteral("两个标记点间有多个力元，请核对请求对应的受力端"),false);
    }
    static const QRegularExpression function("^F[1-8]$");
    static const QRegularExpression reaction(
        R"(^\s*(JOINT|MOTION|CONTACT|SFORCE|VFORCE|GFORCE|VTORQ|VTORQUE)\s*\(\s*([^(),\s]+)\s*,\s*([01])\s*,\s*([234678])\s*,\s*([^(),\s]+)\s*\)\s*$)",
        QRegularExpression::CaseInsensitiveOption);
    int lost=0;
    for (auto it=e.fields.cbegin();it!=e.fields.cend();++it) {
        if (!function.match(it.key()).hasMatch()) continue;
        components.append(QJsonObject{{"field",it.key()},{"expression",it.value()}});
        const auto slot=it.key().mid(1).toInt();
        if (slot!=1 && slot!=5) {
            const auto label=base+QStringLiteral(" · 测量 %1").arg(slot);
            auto id=motionOutput(e,it.value(),label);
            if (id<0) id=tableOutput(e,it.value(),label);
            if (id>=0) {
                const auto unit=objects["plantOutputs"].at(id)["unit"].toString();
                column("plantOutputs",id,"Value",0,slot,unit,1.,label,"I");
                continue;
            }
        }
        static const QRegularExpression variableFunction(
            R"(^\s*VARVAL\s*\(\s*([^(),\s]+)\s*\)\s*$)",QRegularExpression::CaseInsensitiveOption);
        const auto signal=variableFunction.match(unquote(it.value()));
        if (signal.hasMatch() && slot!=1 && slot!=5) {
            const int id=portResults.value(reference(signal.captured(1)),-1);
            if (id<0) {++lost;continue;}
            const auto& output=objects["plantOutputs"].at(id);
            column("plantOutputs",id,"Value",0,slot,output["unit"].toString(),1.,
                   base+" · "+output["name"].toString(),output["end"].toString("I"));
            continue;
        }
        static const QRegularExpression stateFunction(
            R"(^\s*(DIF1?)\s*\(\s*([^(),\s]+)\s*\)\s*$)",QRegularExpression::CaseInsensitiveOption);
        const auto state=stateFunction.match(unquote(it.value()));
        if (state.hasMatch() && slot!=1 && slot!=5) {
            const int target=stateSprings.value(reference(state.captured(2)),-1);
            if (target<0) {++lost;continue;}
            const bool rate=state.captured(1).endsWith('1');
            const bool force=objects["springs"].at(target)["axialState"].toObject()["quantity"]=="Force";
            column("springs",target,force?(rate?"ForceStateRate":"ForceState"):(rate?"StateRate":"StateLength"),
                   0,slot,force?(rate?"N/s":"N"):(rate?"mm/s":"mm"),1.,
                   base+(force?(rate?" · 力变化率":" · 力状态"):(rate?" · 长度变化率":" · 状态长度")),"I");
            continue;
        }
        const auto matched=reaction.match(unquote(it.value()));
        if (!matched.hasMatch() || slot==1 || slot==5) {++lost;continue;}
        const auto operation=matched.captured(1).toUpper();
        const auto axisRef=reference(matched.captured(5));
        if (operation=="GFORCE" || operation=="VFORCE" || operation=="VTORQ" || operation=="VTORQUE") {
            const auto key=(operation=="VTORQ"?QString("VTORQUE"):operation)+"|"+reference(matched.captured(2));
            const int id=measuredLoadIds.value(key,-1);
            const auto& all=objects["markerLoads"];
            if (id<0 || id>=all.size()) {++lost;continue;}
            const auto& load=all.at(id);
            const bool reactionEnd=matched.captured(3)=="1";
            const QString end=reactionEnd?"J":"I";
            const int part=matched.captured(4).toInt();
            const bool moment=part>=6;
            const int k=part-(moment?6:2);
            const int frameId=load.value("axisMarkerId").toInt(-1);
            const bool world=origin(axisRef,false);
            if (!world && (frameId<0 || !markers.contains(axisRef) || markers[axisRef].id!=frameId)) {
                ++lost;continue;
            }
            const auto measure=world?(moment?"Torque":"Force")+end:(moment?QString("ReferenceTorque"):QString("ReferenceForce"));
            const auto local=world?QString():QStringLiteral(" · 载荷坐标系");
            const auto label=base+" · "+load["name"].toString()+local+
                (moment?QStringLiteral(" · 力矩 "):QStringLiteral(" · 力 "))+end+" "+"XYZ"[k];
            column("markerLoads",id,measure,k,slot,moment?"N·mm":"N",!world && reactionEnd?-1.:1.,label,end);
            if (!world) {
                auto item=columns.last().toObject();
                item["frame"]="load";
                item["axisMarkerId"]=frameId;
                columns[columns.size()-1]=item;
            }
            continue;
        }
        if (!origin(axisRef,false)) {++lost;continue;}
        if (matched.captured(1).toUpper()=="SFORCE") {
            const auto ref=reference(matched.captured(2));
            const bool single=scalarLoads.contains(ref);
            const int id=single?scalarLoads.value(ref):stateForces.value(ref,-1);
            const int axis=matched.captured(4).toInt()-2;
            if (id<0 || axis<0 || axis>2) {++lost;continue;}
            const QString end=matched.captured(3)=="0"?"I":"J";
            const QString group=single?"markerLoads":"springs";
            const auto objectName=objects[group].at(id)["name"].toString();
            column(group,id,"Force"+end,axis,slot,"N",1.,base+" · "+objectName+" · 力 "+end+" "+"XYZ"[axis],end);
            continue;
        }
        if (matched.captured(1).toUpper()=="CONTACT") {
            const int id=contacts.value(reference(matched.captured(2)),-1);
            if (id<0) {++lost;continue;}
            const int axis=matched.captured(4).toInt();
            const auto end=matched.captured(3)=="0"?QStringLiteral("I"):QStringLiteral("J");
            const int k=axis-(axis>4?6:2);
            const auto kind=axis>4?QStringLiteral("接触力矩"):QStringLiteral("接触力");
            column("contacts",id,(axis>4?"Torque":"Force")+end,k,slot,axis>4?"N·mm":"N",1.,
                   base+" · "+kind+" "+end+" "+"XYZ"[k],end);
            continue;
        }
        const bool joint=matched.captured(1).toUpper()=="JOINT";
        const int target=(joint?joints:drives).value(reference(matched.captured(2)),-1);
        if (target<0) {++lost;continue;}
        const int axis=matched.captured(4).toInt();
        const bool moment=axis>4,atI=matched.captured(3)=="0";
        const int k=axis-(moment?6:2);
        if (moment && atI) {
            const int jid=joint?target:objects["drives"].at(target)["targetJointId"].toInt(-1);
            if (jid<0 || !QStringList{"Revolute","Fixed","Spherical","Universal","Hooke"}.contains(
                    objects["joints"].at(jid)["jointType"].toString())) {++lost;continue;}
        }
        const auto end=atI?QStringLiteral("I"):QStringLiteral("J");
        const auto kind=joint?QStringLiteral("约束"):QStringLiteral("驱动");
        const auto quantity=moment?QStringLiteral("力矩"):QStringLiteral("力");
        const auto key=joint?"joints":"drives";
        const auto measure=joint?(moment?"ReactionTorque":"ReactionForce"):(moment?"ActuationTorque":"ActuationForce");
        column(key,target,measure,k,slot,moment?"N·mm":"N",atI?-1.:1.,
               base+" · "+kind+quantity+" "+end+" "+"XYZ"[k],end);
    }
    for (auto it=e.fields.cbegin();it!=e.fields.cend();++it)
        if (!function.match(it.key()).hasMatch() &&
            !QStringList{"REQUEST_NAME","ADAMS_ID","COMMENT","COMMENTS","C","OUTPUT_TYPE","I","J","R","RM",
                "I_MARKER_NAME","J_MARKER_NAME","R_MARKER_NAME","COMPONENT_NAMES","COMPONENT_UNITS",
                "COMPONENT_LABELS","RESULTS_NAME","TITLE","NAME"}.contains(it.key()))
            e.issue(QStringLiteral("输出请求中另有参数 %1，需核对映射").arg(it.key()),false);
    if (columns.isEmpty() || lost>0) e.issue(QStringLiteral("请求与公式已留存，尚有不能对应的输出分量"),false);
    if (requestId<=0) e.issue(QStringLiteral("未提供结果文件中的请求标识，不能自动对应外部列"),false);
    e.bind("sourceRequests",requested.size());
    requested.append(QJsonObject{{"key",e.key},{"requestId",requestId},{"name",name},{"type",type},{"i",left},{"j",right},
                                 {"axes",axes},{"fields",components},{"columns",columns},{"created",curves.size()-before}});
}

void Mapper::buildAnalysis()
{
    int ratio=0;
    bool localHht=false;
    int lastScript=-1,stages=0;
    double firstAttempt=0.;
    QJsonArray changes;
    // 配套模型先定义积分器，分析脚本再覆盖。选取文件的先后次序不能改变结果。
    // 脱离源目录重算参数时只保留相对名称，不能因绝对路径为空而把分析脚本放在积分设置之前。
    const auto scriptFile=[&](int file) {
        if (file<0 || file>=out.inputs.size()) return false;
        const auto& f=out.inputs[file];
        return (f.path.isEmpty()?f.label:f.path).endsWith(".acf",Qt::CaseInsensitive);
    };
    auto ordered=rows;
    std::stable_partition(ordered.begin(),ordered.end(),[&](const Entry* e) {return !scriptFile(e->file);});
    for (auto* p:ordered) {
        auto& e=*p;
        if (e.type=="ACCGRAV") {
            checkFlags(e,{});
            checkFields(e,"IGRAV JGRAV KGRAV GRAVITY_FIELD_NAME X_COMPONENT_GRAVITY Y_COMPONENT_GRAVITY Z_COMPONENT_GRAVITY X_COMP Y_COMP Z_COMP ADAMS_ID NAME COMMENTS");
            if (hasGravity) e.issue(QStringLiteral("模型有多条重力定义，请核对最终设置"));
            gravity=Vec(scalar(e,"IGRAV X_COMPONENT_GRAVITY X_COMP"),
                        scalar(e,"JGRAV Y_COMPONENT_GRAVITY Y_COMP"),
                        scalar(e,"KGRAV Z_COMPONENT_GRAVITY Z_COMP"))*(u.length/(u.time*u.time));
            hasGravity=true;
            e.bind("scenarios",0);
        } else if (e.type=="SIMULATE") {
            const bool fromScript=scriptFile(e.file);
            if (timed && (!fromScript || lastScript!=e.file)) {
                e.issue(QStringLiteral("不同来源或独立运行的工况不能自动接续，请核对起算条件"));continue;
            }
            const auto type=field(e,"TYPE",e.variant.isEmpty()?e.flags.value(0):e.variant).toUpper();
            checkFlags(e,type);
            checkFields(e,"END END_TIME DUR DURATION STEPS NUMBER_OF_STEPS DTOUT STEP_SIZE MODEL_NAME INITIAL_STATIC TYPE");
            if (e.fields.contains("TYPE") && !command)
                e.issue(QStringLiteral("分析方式的声明不明确"));
            const auto has=[&](const char* shortKey,const char* full) {
                if (e.fields.contains(shortKey) && e.fields.contains(full)) e.issue("同一时间参数给了两次");
                return e.fields.contains(shortKey) || e.fields.contains(full);
            };
            const bool absolute=has("END","END_TIME"),relative=has("DUR","DURATION");
            const bool specifiedStep=has("DTOUT","STEP_SIZE"),specifiedCount=has("STEPS","NUMBER_OF_STEPS");
            if (absolute && relative) e.issue(QStringLiteral("结束时间与持续时长同时指定，需检查工况起算点"));
            QString kind;
            if (type=="DYN" || type=="DYNAMICS" || type=="TRA" || type=="TRANSIENT" || type=="DYNAMIC")
                kind="Dynamic";
            else if (type=="AUTO_SELECT" && command) {
                kind="Dynamic";
                e.issue(QStringLiteral("源端按自由度自动选择分析方式，当前已建立动力学方案，请核对"),false);
            }
            else if (type=="KIN" || type=="KINEMATICS" || type=="KINEMATIC") kind="Kinematic";
            else if (type=="STA" || type=="STATIC" || type=="STATICS") kind="Static";
            else {e.issue(QStringLiteral("未还原这种分析类型，请检查起算条件"));continue;}
            const bool initial=logical(field(e,"INITIAL_STATIC"));
            if (kind=="Static" && (absolute || relative || specifiedStep || specifiedCount)) {
                e.issue("指定时程的准静态工况需单独核对，不能用单步静平衡代替");continue;
            }
            if (timed && analysis=="Static" && kind=="Dynamic" && !initial) {
                analysis="PreloadedDynamics";
                e.notes<<"使用前一个静平衡状态起算动力学";
            } else if (timed) {
                if (initial || kind=="Static" || (analysis== "PreloadedDynamics"?"Dynamic":analysis)!=kind) {
                    e.issue("续算中重新初始化或改变分析类型，请分别核对状态衔接");continue;
                }
            } else {
                analysis=kind;
                if (initial) {
                    if (kind!="Dynamic") e.issue(QStringLiteral("初始静力平衡与分析类型不一致"));
                    else analysis="PreloadedDynamics";
                }
            }
            lastScript=fromScript?e.file:-1;
            if (kind=="Static") {
                timed=true;e.bind("scenarios",0);continue;
            }
            const double start=stages?duration:0.;
            const double declared=scalar(e,"END END_TIME DUR DURATION",0,true)*u.time;
            const double finish=relative?start+declared:declared;
            const double span=finish-start;
            const double count=scalar(e,"STEPS NUMBER_OF_STEPS",-1);
            if (specifiedCount && (count<1 || count>1000000 || std::floor(count)!=count))
                e.issue("输出步数应为 1 至 1000000 的整数");
            const double stride=specifiedStep?scalar(e,"DTOUT STEP_SIZE")*u.time:count>0?span/count:0.;
            if (specifiedStep && specifiedCount && std::abs(count*stride-span)>1.e-10*std::max(1.,span))
                e.issue(QStringLiteral("输出步长、步数和时长互相冲突"));
            if (!(span>0 && stride>0 && stride<=span+1.e-12 && span/stride<=1000000.+1.e-8 &&
                  std::isfinite(finish) && std::isfinite(stride))) {
                e.issue("输出间隔、结束时间或采样数无效，续算终点必须晚于上段终点");continue;
            }
            if (stages) {
                if (stages>=10000) {e.issue("连续工况超过一万段，请分批复核");continue;}
                changes.append(QJsonObject{{"time",start},{"stepSize",stride}});
            } else step=stride;
            ++stages;
            duration=finish;
            timed=true;
            e.notes<<QStringLiteral("%1 至 %2 s，输出间隔 %3 s%4")
                .arg(start,0,'g',11).arg(finish,0,'g',11).arg(stride,0,'g',11)
                .arg(stages>1?QStringLiteral("，沿用上段末态和全局时间"):QString());
            e.bind("scenarios",0);
        } else if (e.type=="REQUEST") request(e);
        else if (e.type=="OUTPUT" || e.type=="RESULTS") {
            e.notes << QStringLiteral("保留源端输出设置，本地使用运动结果和曲线导出");
        } else if (e.type=="VARIABLE" || e.type=="MEASURE" || e.type=="SCRIPT") {
            if (e.targets.isEmpty()) e.issue(QStringLiteral("保留定义，未执行源端分析、测量或脚本"),false);
        } else if (e.type=="IC" && !command) {
            checkFields(e,"ERROR AERROR VERROR PERROR MAXIT");
            checkFlags(e,{});
            for (const auto& key:e.fields.keys()) {
                double value=0.;
                if (!number(field(e,key),value) || value<=0 || (key=="MAXIT" && std::floor(value)!=value))
                    e.issue("初始条件容差和迭代次数须为正数，迭代次数必须为整数");
                if (!e.unmapped.contains(key)) e.unmapped<<key;
            }
            e.issue("保留源端的初始条件求解设置，本地按当前求解方案检查装配误差",false);
        } else if (e.type=="EQUILIBRIUM") {
            checkFields(e,"ERROR MAXIT PATTERN STABILITY TLIMIT ALIMIT");
            checkFlags(e,{});
            for (const auto& key:e.fields.keys()) e.unmapped<<key;
            e.issue("静力平衡的迭代设置已记录，未自动改写本地求解器的收敛选项",false);
        } else if (e.type=="INTEGRATOR") {
            if (stages>0) {
                e.issue("连续工况中更换积分设置需要分段核对，未沿用最后一段覆盖全程");continue;
            }
            const bool hht=!modalParts.isEmpty() && e.flags.contains("HHT");
            for (const auto& key:e.fields.keys())
                if (key!="HMAX" && !(hht && (key=="ALPHA" || key=="FIXIT" || (key=="HRATIO" && e.fields.contains("FIXIT")))))
                    e.unmapped << key;
            for (const auto& key:e.flags) if (!(hht && key=="HHT")) e.unmapped << key;
            if (!modalParts.isEmpty() && e.flags.contains("HHT")) {
                localHht=true;
                const double alpha=scalar(e,"ALPHA",-.3);
                if (alpha<-1./3 || alpha>0.) e.issue("HHT 耗散系数超出允许范围");
                else {
                    solverSettings["integratorAlpha"]=alpha;
                    solverSettings["mnfIntegratorType"]="HHT";
                    e.bind("scenarios",0);
                }
                if (e.fields.contains("FIXIT")) {
                    const double fixed=scalar(e,"FIXIT");
                    const double count=scalar(e,"HRATIO",1);
                    if (fixed<1 || fixed>10 || std::floor(fixed)!=fixed || count<1 ||
                        count>100000 || std::floor(count)!=count) e.issue("请核对固定迭代次数和每帧的积分步数");
                    else {
                        ratio=int(count);
                        e.notes<<QStringLiteral("保留输出间隔与内部步长的比例，本地按误差控制校正次数");
                    }
                } else if (e.fields.contains("HRATIO")) e.issue("未启用固定步长，积分步数比例未生效",false);
            }
            if (e.fields.contains("HINIT")) {
                firstAttempt=scalar(e,"HINIT")*u.time;
                if (!std::isfinite(firstAttempt) || firstAttempt<=0.) e.issue("起始积分步长必须是正数");
                else e.notes<<QStringLiteral("起始尝试步长 %1 s，不代表输出间隔或全过程的积分上限")
                              .arg(firstAttempt,0,'g',10);
            }
            if (e.fields.contains("HMAX")) {
                const double maxStep=scalar(e,"HMAX")*u.time;
                if (!std::isfinite(maxStep) || maxStep<=0) e.issue("最大积分步长必须是正数");
                else if (!modalParts.isEmpty()) {
                    solverSettings["mnfMaxInternalStep"]=maxStep;
                    e.bind("scenarios",0);
                    e.notes<<QStringLiteral("模态求解的最大内部步长为 %1 s，结果输出间隔单独保留").arg(maxStep,0,'g',10);
                } else {
                    solverSettings["maxInternalStep"]=maxStep;
                    e.bind("scenarios",0);
                    e.notes<<QStringLiteral("动力学步长上限 %1 s，输出间隔单独保留").arg(maxStep,0,'g',10);
                }
            }
            e.issue(!solverSettings.isEmpty()?QStringLiteral("使用本地积分方法，须复核误差限和结果收敛性"):
                    QStringLiteral("原始积分设置仅作记录，请在求解方案核对本地积分器与精度"),false);
        }
    }
    // 用完整约束和受力结构识别展开的离散绳。显示名称、文件名和源端注释不决定求解设置。
    int segments=0,beams=0,guides=0;
    if (!command) for (const auto* e:rows) {
        if (e->type=="JPRIM" && e->flags.contains("INLINE")) ++guides;
        if (e->type=="GFORCE" && e->fields.contains("JFLOAT") &&
            e->originalFields.value("FX").contains("DX(",Qt::CaseInsensitive) &&
            e->originalFields.value("FX").contains("AZ(",Qt::CaseInsensitive) &&
            e->originalFields.value("FY").contains("GFORCE(",Qt::CaseInsensitive)) ++beams;
        if (e->type=="VFORCE" && e->fields.contains("JFLOAT") &&
            e->originalFields.value("FZ").contains("BISTOP(",Qt::CaseInsensitive)) ++segments;
    }
    const auto bodies=objects.value("bodies");
    const bool segmented=segments>=2 && beams==segments-1 && guides>=beams &&
        std::any_of(bodies.cbegin(),bodies.cend(),
                    [](const auto& b){return hasAlgebraicInertia(b);});
    const bool initialResponse=segmented && !timed && analysis=="Dynamic";
    if (segmented)
        out.warnings << QStringLiteral("离散绳需核对轮槽附近的初始内力、面外转动及轴反力。延长时程前请减小积分步长作收敛对照");
    if (!timed) {
        // 缺工况时仅建立有明确标记的试算方案。细步长模型不能默认推算一整秒；
        // 起始尝试步长只作为试算采样的量级提示，不能改写真实工况或积分上限。
        const auto maxKey=modalParts.isEmpty()?"maxInternalStep":"mnfMaxInternalStep";
        const double upper=solverSettings.value(maxKey).toDouble(step);
        if (upper>0. && upper<step) step=upper;
        if (firstAttempt>1.e-12 && firstAttempt<step) step=firstAttempt;
        duration=1000.*step;
        if (initialResponse) {
            // 无原工况时只看初始响应。试算的 20 ns 来自 15/60 段模型的逐步减半复核。
            // 有原工况时不代改终时、采样或积分上限。明确给出的 HMAX 在试算中也应保留。
            constexpr double verifiedStep=2.e-8;
            if (!solverSettings.contains(maxKey)) solverSettings[maxKey]=std::min(step,verifiedStep);
            const double inner=std::min(verifiedStep,solverSettings.value(maxKey).toDouble());
            step=std::min(step,solverSettings.value(maxKey).toDouble()>inner?inner:10.*inner);
            duration=100.*step;
            out.warnings.prepend(QStringLiteral("缺少原工况，仅试算初始响应 %1 s，输出间隔 %2 s，积分间隔不超过 %3 s。请先核对绳段受力")
                .arg(duration,0,'g',10).arg(step,0,'g',10).arg(std::min(step,inner),0,'g',10));
        } else if (!canExpandDiscreteCable(out)) {
            out.warnings << QStringLiteral("缺少原工况，仅建立 %1 s 试算，输出间隔 %2 s。请配对分析文件或在求解方案核对时长和步长")
                .arg(duration,0,'g',10).arg(step,0,'g',10);
        }
    }
    if (!hasGravity) out.warnings << QStringLiteral("未定义重力，本地方案不施加重力");
    if (!changes.isEmpty() && localHht && ratio>0)
        out.errors<<"固定比例的模态积分暂不能跨不同的输出间隔执行，请逐段核对";
    if (localHht && ratio>0) {
        const double inner=step/ratio;
        if (solverSettings.contains("mnfMaxInternalStep") && solverSettings["mnfMaxInternalStep"].toDouble()<inner)
            out.errors<<"固定步数与最大内部步长冲突，需核对求解方案";
        solverSettings["mnfMaxInternalStep"]=inner;
    }
    if (solverSettings.contains("mnfMaxInternalStep")) {
        const double count=duration/solverSettings.value("mnfMaxInternalStep").toDouble();
        if (!std::isfinite(count) || count>1.e8)
            out.errors<<"模态积分步数过多，请核查时间单位、时长和最大内部步长";
    }
    if (!stateSprings.isEmpty() && analysis!="Dynamic")
        out.errors<<"带独立反馈状态的拉压弹簧需要动力学分析，请核对初值和分析类型";
    auto scenario=entity(0,timed?QStringLiteral("导入工况"):QStringLiteral("试算（待补工况）"));
    if (initialResponse) scenario["name"]=QStringLiteral("离散绳初始响应（试算）");
    scenario["endTime"]=duration; scenario["stepSize"]=step;
    scenario["analysisType"]=analysis;scenario["gravity"]=point(gravity);
    scenario["curveRequests"]=curves;
    for (const auto& item:objects.value("bodies")) if (hasAlgebraicInertia(item)) {
        if (analysis!="Dynamic") out.errors<<"无惯量导向部件需要动力学分析";
        scenario["usePreset"]=false;
        scenario["solverType"]="SPARSE_QR";
        scenario["integratorType"]="NEWMARK";
        scenario["integratorMaxIters"]=30;
        scenario["integratorTol"]=1.e-9;
        out.warnings<<"导向部件保留原有零惯量，已选择二阶隐式积分和稀疏直接求解。请按最短运动周期核对步长";
        break;
    }
    if (!changes.isEmpty()) scenario["outputChanges"]=changes;
    for (auto it=solverSettings.constBegin();it!=solverSettings.constEnd();++it) scenario[it.key()]=it.value();
    objects["scenarios"].append(scenario);
}

void Mapper::finish()
{
    static const QSet<QString> metadata{"TITLE","STYLE","DEFAULTS","MODEL","MATERIAL","UPDATE","GUARD","SKIPPED",
        "OUTPUT","RESULTS","END","STOP","DATASET","OUTPUT_NAME","COMMENT","SOURCE_COMMANDS","CAB_CREATE","CAB_SYSTEM","DEPENDENCY","INSTANCE_VALUE"};
    QJsonArray bindings;
    if (!command) {
        const auto array=[&](const QString& name) {
            QJsonArray list;
            for (const auto& item:objects.value(name)) list.append(item);
            return list;
        };
        const auto error=checkAlgebraicInertia(array("bodies"),array("joints"),array("drives"));
        if (!error.isEmpty()) {
            QSet<int> missing;
            for (const auto& body:objects.value("bodies"))
                if (hasAlgebraicInertia(body)) missing.insert(body["id"].toInt(-1));
            for (const auto& part:parts)
                if (part.definition && missing.contains(part.id)) part.definition->issue(error);
        }
    }
    const bool pending=command && canExpandDiscreteCable(out);
    for (auto* p:rows) {
        auto& e=*p;
        if (pending && e.level==Level::Recorded && (e.type=="CAB_ANCHOR" || e.type=="CAB_PULLEY" ||
                                                    e.type=="CAB_PROFILE")) {
            e.notes << QStringLiteral("参数已读取，随绳路一起展开");
            continue;
        }
        if (e.level==Level::Recorded && !metadata.contains(e.type)) {
            if (e.type=="FLOATING" && command)
                e.issue(QStringLiteral("没有独立载荷引用此浮动标记，不创建额外挂点"),false);
            else if (e.type=="DIFF") e.issue("独立微分方程尚未接入力元，请核对求解时的状态和反馈关系");
            else if (e.type=="GCON") e.issue(QStringLiteral("通用约束需还原完整方程，不能按普通运动副代替"));
            else if (e.type=="FIELD") e.issue(QStringLiteral("场力需保留完整耦合矩阵，不可截成六向衬套"));
            else if (e.type=="FLEX_BODY") e.issue(QStringLiteral("需补齐柔性体文件，并核对接口与振型"));
            else e.issue(QStringLiteral("未映射的对象或行为，请核对类型及原始参数"));
        }
        if (!e.targets.isEmpty() && !cableAliases.contains(&e)) bindings.append(QJsonObject{{"file",e.file},{"line",e.line},
            {"source",e.key},{"kind",e.type},{"useSourceName",e.fields.contains("NAME")},
            {"targets",QJsonArray::fromStringList(e.targets)}});
    }
    if (out.problemCount(true)) return;
    QJsonObject motion;
    for (auto it=objects.cbegin();it!=objects.cend();++it) {
        QJsonArray a;
        for (const auto& item:it.value()) a.append(item);
        if (!a.isEmpty()) motion[it.key()]=a;
    }
    QJsonArray files;
    for (const auto& file:out.inputs) files.append(QJsonObject{{"name",file.label},
        {"digest",QString::fromLatin1(file.digest.toHex())},{"version",file.version}});
    QJsonObject migration{{"version",2},{"origin",out.origin},{"files",files},
        {"assisted",out.assisted},{"format",out.format},{"model",out.model},{"bindings",bindings},
        {"sourceRequests",requested},{"designValues",parametersUsed},{"shapes",visual},{"cableRoutes",out.cableRoutes},
        {"hasSourceScenario",timed},{"warnings",QJsonArray::fromStringList(out.warnings)},
        {"differences",out.problemCount(false)},{"units",QJsonObject{{"lengthToMm",u.length},
          {"massToKg",u.mass},{"timeToSeconds",u.time},{"forceToN",u.force},{"angleToRad",u.angle}}}};
    if (!out.sourceUnitChoice.isEmpty()) migration["sourceUnitChoice"]=out.sourceUnitChoice;
    if (!modalFiles.isEmpty()) migration["modalFiles"]=modalFiles;
    if (!hingeFrames.isEmpty()) migration["hingeFrames"]=hingeFrames;
    if (!ports.isEmpty()) migration["ports"]=ports;
    if (!runtimeVariables.isEmpty()) migration["runtimeVariables"]=runtimeVariables;
    if (!constantArrays.isEmpty()) migration["constantArrays"]=constantArrays;
    if (!sourceEquations.isEmpty()) migration["sourceEquations"]=sourceEquations;
    if (!out.recipe.isEmpty()) {
        migration["recipe"]=out.recipe;
        migration["cableApproximation"]=options.allowCableApproximation;
        migration["cableDamping"]=options.equivalentCableDamping;
        migration["separatePulleys"]=options.restorePulleyBodies;
    }
    // 保存上次源端映射初值。用户修改模型后，仍可逐属性识别两边的变化。
    migration["baseline"]=motion;
    out.document.root={{"formatVersion",MotionOcc::requiredMotionVersion(motion,migration)},{"description",out.model},{"motionData",motion},{"modelMigration",migration}};
    if (!modalFiles.isEmpty()) {
        QString problem;
        if (!MotionOcc::NativeMnfAssets::restore(out.document,problem)) out.errors<<problem;
    }
}

void Mapper::run()
{
    prepare();
    if (!out.errors.isEmpty()) return;
    collectParts();
    collectMarkers();
    assembleJointStarts();
    collectGeometry();
    linkGeometry();
    buildBodies();
    buildJoints();
    bindModalParts();
    buildCouplers();
    collectTables();
    buildDrives();
    buildForces();
    buildCableRoutes();
    buildSignalOutputs();
    buildAnalysis();
    recordPassiveStates();
    finish();
}

void mapDocument(Preview& out,const Options& options)
{
    Mapper(out,options).run();
}
} // namespace MxMotionExt::Migration
