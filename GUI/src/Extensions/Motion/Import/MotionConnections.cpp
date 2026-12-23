#include "MotionMapping_p.h"
#include <algorithm>
#include <QLocale>

namespace MxMotionExt::Migration {
namespace {
constexpr double degree=0.017453292519943295769;

bool near(const Vec& a,const Vec& b,double tolerance=1.e-5)
{
    return (a-b).norm()<=tolerance;
}

QString kind(const Entry& e)
{
    return e.variant.isEmpty()?e.flags.value(0):e.variant;
}

bool rigidReference(const QMap<QString,Part>& parts,int id)
{
    for (const auto& p:parts)
        if (p.id==id) return !p.definition || p.definition->flags.contains("GROUND");
    return false;
}

void ends(QJsonObject& o,const Marker& i,const Marker& j)
{
    o["bodyIId"]=i.body; o["bodyJId"]=j.body;
    o["localI"]=point(i.p);o["localJ"]=point(j.p);
    o["markerIId"]=i.id;o["markerJId"]=j.id;
}
}

void Mapper::distance(Entry& e)
{
    checkFields(e,"FUNCTION I J NAME COMMENTS");
    checkFlags(e,{});
    static const QRegularExpression constantDistance(
        R"(^\s*DM\s*\(\s*([^,()]+),\s*([^,()]+)\)\s*-\s*([\d.EeDd+\-]+)\s*$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto match=constantDistance.match(field(e,"FUNCTION"));
    double d=0;
    if (!match.hasMatch() || !number(match.captured(3),d) || d<=0) {
        e.issue(QStringLiteral("通用约束未化为两点定长方程，不能按普通运动副替代"));
        return;
    }
    auto* i=findMarker(e,match.captured(1));
    auto* j=findMarker(e,match.captured(2));
    if (!i || !j) return;
    if (i->body==j->body || std::abs((i->p-j->p).norm()-d*u.length)>1.e-6*std::max(1.,d*u.length)) {
        e.issue(QStringLiteral("定长方程两端重合或初始长度与方程不符"));
        return;
    }
    const int id=next("distanceConstraints");
    auto o=entity(id,displayName(e,"定长约束",id));
    o["markerIId"]=i->id;o["markerJId"]=j->id;o["length"]=d*u.length;
    add(e,"distanceConstraints",o);
}

void Mapper::matrixField(Entry& e)
{
    checkFields(e,"I J KMATRIX CMATRIX CRATIO LENGTH FORCE FORMULATION NAME COMMENTS");
    checkFlags(e,{});
    if (field(e,"FORMULATION","LINEAR").toUpper()!="LINEAR" ||
        (e.fields.contains("CMATRIX") && e.fields.contains("CRATIO"))) {
        e.issue(QStringLiteral("仅接受线性场力，阻尼矩阵和比例阻尼不可同时给出"));
        return;
    }
    Marker *i,*j;
    if (!pair(e,i,j)) return;
    const auto build=[&](const QString& fieldName, bool matrix) {
        QJsonArray data;
        const int count=matrix?36:6;
        const bool isReference=fieldName=="LENGTH";
        const bool missing=!e.fields.contains(fieldName);
        const auto inputs=splitList(field(e,fieldName));
        if ((!missing && inputs.size()!=count) || (missing && fieldName=="KMATRIX"))
            e.issue(QStringLiteral("%1 需要 %2 个分量").arg(fieldName).arg(count));
        for (int n=0;n<count;++n) {
            const int r=matrix?n/6:n;
            double val=0;
            // 源数据按列给出。工作台按行保存，非对称刚度和阻尼必须显式换序。
            const auto src=matrix?(n%6)*6+r:n;
            if (!missing && !number(inputs.value(src),val,isReference && r>=3?u.angle:0))
                e.issue(QStringLiteral("场力包含未解析的量或单位"));
            const double rowScale=isReference?(r<3?u.length:1.):(r<3?u.force:u.moment());
            const double colScale=matrix && n%6<3?u.length:1.;
            data.append(val*rowScale/colScale*(fieldName=="CMATRIX"?u.time:1.));
        }
        return data;
    };
    const int id=next("matrixFields");
    auto o=entity(id,displayName(e,"矩阵场力",id));
    o["markerIId"]=i->id;o["markerJId"]=j->id;
    o["stiffnessMatrix"]=build("KMATRIX",true);
    if (e.fields.contains("CRATIO")) o["dampingRatioTime"]=scalar(e,"CRATIO")*u.time;
    else o["dampingMatrix"]=build("CMATRIX",true);
    o["reference"]=build("LENGTH",false);
    o["preload"]=build("FORCE",false);
    add(e,"matrixFields",o);
}

void Mapper::buildJoints()
{
    static const QMap<QString,QString> types{
        {"REVOLUTE","Revolute"},{"TRANSLATIONAL","Translational"},{"CYLINDRICAL","Cylindrical"},
        {"SPHERICAL","Spherical"},{"FIXED","Fixed"},{"HOOKE","Hooke"},{"UNIVERSAL","Universal"},
        {"PLANAR","Planar"},{"CONVEL","ConstantVelocity"},{"ORIENTATION","Direction"},
        {"PERPENDICULAR","Perpendicular"},{"PARALLEL","Parallel"},{"INPLANE","PointPlane"},
        {"INLINE","PointLine"}};
    for (auto* p:rows) {
        auto& e=*p;
        if (e.type=="GCON") { distance(e); continue; }
        const bool primitive=e.type=="JPRIM";
        if (e.type!="JOINT" && !primitive) continue;
        const QString variant=kind(e);
        if (primitive && !QStringList{"INLINE","INPLANE","PARALLEL","PERPENDICULAR","ORIENTATION"}.contains(variant)) {
            e.issue("基本约束类型无法对应，请核对源端定义");continue;
        }
        if (variant=="RACKPIN") continue;
        if (!types.contains(variant)) {
            e.issue(QStringLiteral("尚未转换这种约束 %1").arg(variant));
            continue;
        }
        QString allowed="JOINT_NAME JPRIM_NAME ADAMS_ID I J I_MARKER_NAME J_MARKER_NAME COMMENTS NAME";
        if (!primitive && (variant=="REVOLUTE" || variant=="TRANSLATIONAL"))
            allowed+=!command?" IC":variant=="REVOLUTE"?" ROTATIONAL_IC ANGULAR_VELOCITY_IC":" TRANSLATIONAL_IC VELOCITY_IC";
        checkFields(e,allowed);
        checkFlags(e,variant);
        Marker *i,*j;
        if (!pair(e,i,j)) continue;
        const auto key=reference(e.key);
        auto& registry=primitive?primitives:joints;
        if (registry.contains(key) || key.isEmpty()) {
            e.issue(QStringLiteral("运动副名称缺失或重复"));
            continue;
        }
        const QString type=types[variant];
        if (type=="Perpendicular" && std::abs(i->r.col(2).dot(j->r.col(2)))>1.e-6)
            e.issue("垂直约束的两根轴线在初始位置不垂直");
        Vec zi=i->r.col(2),zj=j->r.col(2);
        const int id=next("joints");
        auto o=entity(id,displayName(e,type=="Revolute"?"旋转副":type=="Translational"?"移动副":
                    type=="Spherical"?"球铰副":type=="Fixed"?"固定副":type=="Cylindrical"?"圆柱副":
                    type=="Universal" || type=="Hooke"?"万向副":"运动副",id));
        o["jointType"]=type;
        o["actionBodyId"]=i->body;o["baseBodyId"]=j->body;
        const Vec separation=i->p-j->p;
        if (type=="Translational" || type=="Revolute" || type=="Cylindrical") {
            const auto offset=separation.dot(zi);
            const auto angle=std::atan2(j->r.col(1).dot(i->r.col(0)),j->r.col(0).dot(i->r.col(0)));
            jointZero[id]=qMakePair(std::abs(offset)<1.e-10?0.:offset,std::abs(angle)<1.e-12?0.:angle);
        }
        const bool slide=type=="Translational" || type=="Cylindrical" || type=="PointLine";
        const bool axial=type=="Revolute" || slide || type=="Parallel" || type=="Planar";
        if (axial && type!="PointLine" && zi.cross(zj).norm()>1.e-6)
            e.issue(QStringLiteral("两侧轴线方向不一致，请先确认装配初态"));
        bool coincident=near(i->p,j->p);
        if (slide) coincident=separation.cross(zj).norm()<1e-5;
        if (type=="Planar" || type=="PointPlane") coincident=std::abs(separation.dot(zj))<1e-5;
        if (!coincident && type!="Parallel" && type!="Perpendicular" && type!="Direction")
            e.issue(QStringLiteral("两端初始位置不满足约束，请检查标记点和单位"));
        o["origin"]=point(i->p);
        o["axis"]=point(type=="PointLine" || type=="PointPlane"?zj:zi);
        if (type=="Universal" || type=="Hooke") {
            const bool hooke=type=="Hooke";
            const Vec pi=i->r.col(hooke?0:2),pj=j->r.col(hooke?1:2);
            if (std::abs(pi.dot(pj))>1.e-6)
                e.issue(QStringLiteral("万向副销轴不垂直，请检查标记点方向"));
            o["actionPin"]=point(pi);o["basePin"]=point(pj);
            o["actionSpin"]=point(i->r.col(hooke?2:0));
            o["baseSpin"]=point(j->r.col(hooke?2:0));
        }
        if (type=="ConstantVelocity" || type=="Perpendicular") {
            o["actionVector"]=point(zi);o["baseVector"]=point(zj);
        }
        if (type=="Revolute") {
            // 转轴不足以确定源端停用的正交方程。另存基端标记坐标，核对反力时读取。
            // 求解数据的数值标识只用于稳定引用。日志按原前处理器保存的名称核对，不能靠显示顺序配对。
            QJsonObject frame{{"joint",id},{"key",e.key},{"i",i->body},{"j",j->body},
                              {"origin",point(i->p)},{"axis",point(zi)},{"x",point(j->r.col(0))},{"y",point(j->r.col(1))}};
            if (!e.sourceLabel.isEmpty()) frame["logName"]=e.sourceLabel;
            hingeFrames.append(frame);
        }
        modalJoint(e,*i,id);modalJoint(e,*j,id);
        registry[key]=id;
        add(e,"joints",o);
    }
}

void Mapper::buildCouplers()
{
    for (auto* p:rows) {
        auto& e=*p;
        if (e.type=="JOINT" && kind(e)=="RACKPIN") {
            checkFields(e,"I J PD NAME");
            Marker *i,*j;
            if (!pair(e,i,j)) continue;
            int rev=-1,slide=-1;
            for (auto& o:objects["joints"]) {
                const auto orient=[&](int body) {
                    const int a=o["actionBodyId"].toInt(),b=o["baseBodyId"].toInt();
                    return a==body || b==body;
                };
                if (o["jointType"]=="Revolute" && orient(i->body)) rev=rev==-1?o["id"].toInt():-2;
                if (o["jointType"]=="Translational" && orient(j->body)) slide=slide==-1?o["id"].toInt():-2;
            }
            if (rev<0 || slide<0) {e.issue(QStringLiteral("齿轮齿条对应的转动副与移动副不唯一"));continue;}
            const int id=next("couplings");
            auto o=entity(id,displayName(e,"齿轮齿条",id));
            o["couplingType"]="GearRack";
            o["firstJointId"]=rev;o["secondJointId"]=slide;
            o["radius"]=scalar(e,"PD",0,true)*u.length*.5;
            if (o["radius"].toDouble()<=0) e.issue(QStringLiteral("必须给出正的分度圆直径"));
            e.issue(QStringLiteral("已按关联副换算节圆半径，请复核方向和初始相位"),false);
            add(e,"couplings",o);
        } else if (e.type=="COUPLER") {
            checkFields(e,"COUPLER_NAME ADAMS_ID JOINT_NAME JOINTS JOINT MOTION_MULTIPLIERS MULTIPLIERS "
                          "SCALES TYPE_OF_FREEDOM TYPE COMMENTS NAME FIRST_SCALE_FACTOR SECOND_SCALE_FACTOR "
                          "THIRD_SCALE_FACTOR FIRST_ANGULAR_SCALE_FACTOR SECOND_ANGULAR_SCALE_FACTOR THIRD_ANGULAR_SCALE_FACTOR");
            checkFlags(e,{});
            const auto names=splitList(field(e,"JOINT_NAME JOINTS JOINT"));
            auto coefficients=splitList(field(e,"MOTION_MULTIPLIERS MULTIPLIERS SCALES"));
            const int count=names.size();
            if (count<2 || count>3) {e.issue("线性传动需要两个或三个运动副");continue;}
            if ((e.fields.contains("SCALES") && (e.fields.contains("MOTION_MULTIPLIERS") || e.fields.contains("MULTIPLIERS"))) ||
                (e.fields.contains("TYPE_OF_FREEDOM") && e.fields.contains("TYPE"))) {
                e.issue("传动系数或方向重复指定，请保留一组定义");continue;
            }
            const bool arrayMode=e.fields.contains("MOTION_MULTIPLIERS") || e.fields.contains("MULTIPLIERS") ||
                                 e.fields.contains("SCALES");
            if (command && count==2 && coefficients.size()==3) {
                double spare=0.;
                if (number(coefficients.last(),spare) && spare==0.) {
                    coefficients.removeLast();e.notes<<"两副传动的末项为未启用的零占位，保留两项有效系数";
                }
            }
            if (!arrayMode) coefficients.clear();
            const QStringList order{"FIRST","SECOND","THIRD"};
            for (int k=0;k<order.size();++k) {
                const auto plain=order[k]+"_SCALE_FACTOR",angular=order[k]+"_ANGULAR_SCALE_FACTOR";
                const bool linear=e.fields.contains(plain),angle=e.fields.contains(angular);
                if (!linear && !angle) continue;
                if (arrayMode || !command || k>=count || (linear && angle) || coefficients.size()!=k) {
                    e.issue("传动系数重复或顺序不完整，请检查各副的系数");break;
                }
                double scalar=0.;
                if (!number(field(e,angle?angular:plain),scalar,angle?u.angle:0.)) {
                    e.issue("传动系数含无效的数值或角度单位");break;
                }
                coefficients.append(QString::number(scalar,'g',17));
            }
            if (e.level==Level::Blocked) continue;
            if (coefficients.size()==count-1 && e.fields.contains("SCALES")) coefficients.prepend("1");
            if (coefficients.size()!=count) {e.issue("请为各自由度提供非零的传动系数");continue;}
            const auto declaration=unquote(field(e,"TYPE_OF_FREEDOM TYPE")).toUpper();
            const auto dofs=declaration.isEmpty()?QStringList{}:declaration.split(QRegularExpression("[:_,]"));
            if (dofs.size()>count || (command && !dofs.isEmpty() && dofs.size()!=count)) {
                e.issue("传动的自由度个数与运动副不符");continue;
            }
            QJsonArray terms;
            QSet<int> selected;
            bool slides=count==2;
            for (int k=0;k<count;++k) {
                const int id=joints.value(reference(names[k]),-1);
                if (id<0 || selected.contains(id)) {e.issue("耦合关系引用了重复或不存在的运动副");break;}
                selected.insert(id);
                const auto joint=objects["joints"].at(id);
                const auto type=joint["jointType"].toString();
                const auto dof=dofs.value(k).trimmed();
                const bool rotation=QStringList{"R","ROT","ROTATIONAL","ROTATION"}.contains(dof) ||
                                    (dof.isEmpty() && type=="Revolute");
                const bool translation=QStringList{"T","TRAN","TRANS","TRANSLATIONAL","TRANSLATION"}.contains(dof) ||
                                       (dof.isEmpty() && type=="Translational");
                if ((!rotation && !translation) || (type!="Cylindrical" && type!=(rotation?"Revolute":"Translational"))) {
                    e.issue("传动方向与运动副不符，圆柱副需明确指定转动或平移");break;
                }
                slides&=type=="Translational";
                double value=0;
                // 求解文件中无角度后缀的量使用弧度。长度坐标由源单位变为毫米，故系数反向换算。
                if (!number(coefficients[k],value,1.) || value==0.) {e.issue("传动系数必须为有限的非零数");break;}
                if (translation) value/=u.length;
                if (!std::isfinite(value) || value==0.) {e.issue("传动系数转换后超出有效范围");break;}
                const auto zero=jointZero.value(id);
                const double initial=rotation?zero.second:zero.first;
                QJsonObject term{{"jointId",id},{"coordinate",rotation?"Rotation":"Translation"},{"weight",value}};
                if (initial!=0.) {
                    term["initial"]=initial;
                    slides=false;
                    e.notes<<QStringLiteral("已保留标记间的装配偏置 %1 %2，起算时按传动关系定位")
                        .arg(initial,0,'g',10).arg(rotation?"rad":"mm");
                }
                terms.append(term);
                e.dependsOn<<names[k];
            }
            if (terms.size()!=count || e.level==Level::Blocked) continue;
            if (slides) {
                const auto x=terms.at(0).toObject(),y=terms.at(1).toObject();
                const double ratio=-x["weight"].toDouble()/y["weight"].toDouble();
                if (!std::isfinite(ratio) || ratio==0.) {e.issue("行程比例无效，请核对传动系数");continue;}
                const int id=next("couplings");
                auto o=entity(id,displayName(e,"行程耦合",id));
                o["couplingType"]="Cable";o["firstJointId"]=x["jointId"];o["secondJointId"]=y["jointId"];
                o["ratio"]=std::abs(ratio);o["reverse"]=ratio<0;
                e.notes << QStringLiteral("仅为双向行程约束，不产生实体绳段或轮槽摩擦");
                add(e,"couplings",o);
            } else {
                const int id=next("coordinateCouplings");
                auto o=entity(id,displayName(e,"行程关联",id));
                o["terms"]=terms;
                e.notes<<QStringLiteral("按各副行程或转角的加权和建立一条约束，系数在导入参数中可改");
                add(e,"coordinateCouplings",o);
            }
        }
    }
}

void Mapper::buildDrives()
{
    for (auto* p:rows) {
        auto& e=*p;
        if (e.type!="MOTION") continue;
        const int target=joints.value(reference(field(e,"JOINT_NAME JOINT")),-1);
        if (target<0) {e.issue(QStringLiteral("运动驱动未引用已映射的运动副"));continue;}
        checkFlags(e,"TRANSLATIONAL TRANSLATION ROTATIONAL ROTATION Z B3 DISPLACEMENT VELOCITY ACCELERATION");
        const auto jt=objects["joints"][target].value("jointType").toString();
        QString type=field(e,"TYPE_OF_FREEDOM TYPE").toUpper();
        for (const auto& flag:e.flags)
            if (flag.startsWith("ROT") || flag.startsWith("TRANS") || flag=="B3" || flag=="Z") type=flag;
        if (type.isEmpty() && jt=="Revolute") type="ROTATION";
        if (type.isEmpty() && jt=="Translational") type="TRANSLATION";
        const bool rotation=type.startsWith("ROT") || type=="B3";
        if ((!rotation && !type.startsWith("TRANS") && type!="Z") ||
            (jt!="Cylindrical" && jt!=(rotation?"Revolute":"Translational"))) {
            e.issue(QStringLiteral("驱动方向与目标副自由度不一致"));continue;
        }
        const auto derivative=driveDerivative(e);
        const bool velocity=derivative=="VELOCITY";
        const bool acceleration=derivative=="ACCELERATION";
        const int levels=int(e.flags.contains("DISPLACEMENT"))+int(e.flags.contains("VELOCITY"))+
            int(e.flags.contains("ACCELERATION"))+int(e.fields.contains("TIME_DERIVATIVE"));
        if (levels>1 || (!velocity && !acceleration && derivative!="DISPLACEMENT")) {
            e.issue(QStringLiteral("请为驱动指定唯一的位移、速度或加速度阶次"));continue;
        }
        QString fields="MOTION_NAME ADAMS_ID TYPE_OF_FREEDOM TYPE JOINT_NAME JOINT TIME_DERIVATIVE FUNCTION NAME COMMENTS";
        if (velocity || acceleration) fields+=!command?" ICDISP":rotation?" ROTATIONAL_DISPLACEMENT_IC":" DISPLACEMENT_IC";
        if (acceleration) fields+=!command?" ICVEL":rotation?" ROTATIONAL_VELOCITY_IC":" VELOCITY_IC";
        checkFields(e,fields);
        const auto duplicate=[&](const QJsonObject& row) {
            return row["targetJointId"]==target && row["motionType"]==(rotation?"Rotation":"Translation");
        };
        const auto& current=objects["drives"];
        if (std::any_of(current.cbegin(),current.cend(),duplicate)) {
            e.issue(QStringLiteral("同一自由度已指定另一条驱动"));continue;
        }
        const double scale=(rotation?1/degree:u.length)/(velocity?u.time:1.);
        QString expression;
        if (acceleration) {
            const double initialRate=initialDriveRates.value(&e,0.)/(rotation?degree:1.);
            if (!accelerationPosition(field(e,"FUNCTION"),u.time,scale,initialRate,expression)) {
                e.issue("该加速度函数无法解析积分，请提供关于时间的多项式或等价的位移曲线");continue;
            }
            e.notes<<QStringLiteral("已按原始加速度和初速度 %1 %2 解析积分，位移从装配位置起算")
                .arg(initialRate,0,'g',10).arg(rotation?"°/s":"mm/s");
        } else if (!compileFormula(field(e,"FUNCTION"),u.time,scale,expression)) {
            e.issue(QStringLiteral("驱动函数包含未转换的运算或引用，请检查时间基准和单位"));continue;
        }
        // 运动副由装配姿态建立，位置表达式需要扣除原标记架之间的初始行程或扭角。
        const auto zero=jointZero.value(target);
        const auto initial=rotation?zero.second/degree:zero.first;
        if (!velocity && !acceleration && initial!=0.) {
            expression="("+expression+")-("+QString::number(initial,'g',QLocale::FloatingPointShortest)+")";
            e.notes<<QStringLiteral("位置指令已扣除装配偏置 %1 %2，速度和加速度沿用原函数")
                .arg(initial,0,'g',10).arg(rotation?"°":"mm");
        }
        const int id=next("drives");
        auto o=entity(id,displayName(e,"驱动",id));
        o["driveType"]="JointDrive";
        o["targetJointId"]=target;
        o["motionType"]=rotation?"Rotation":"Translation";
        o["controlMode"]=velocity?"Velocity":"Position";
        o["expression"]=expression;
        drives[reference(e.key)]=id;
        add(e,"drives",o);
    }
}

void Mapper::bushing(Entry& e,const Marker& i,const Marker& j)
{
    checkFields(e,"BUSHING_NAME ADAMS_ID NAME I J I_MARKER_NAME J_MARKER_NAME STIFFNESS DAMPING TSTIFFNESS TDAMPING FORCE_PRELOAD TORQUE_PRELOAD K C KT CT FORCE TORQUE COMMENTS");
    checkFlags(e,{});
    const auto v=[&](const char* key,double factor) {return triple(e,key,factor);};
    const Vec k=v("STIFFNESS K",u.force/u.length),c=v("DAMPING C",u.force*u.time/u.length);
    const Vec kt=v("TSTIFFNESS KT",u.moment()),ct=v("TDAMPING CT",u.moment()*u.time);
    const Vec f=v("FORCE_PRELOAD FORCE",u.force),t=v("TORQUE_PRELOAD TORQUE",u.moment());
    const auto six=[](const Vec& a,const Vec& b) {
        auto result=values(a);
        for (const auto item:values(b)) result.append(item);
        return result;
    };
    // 六向系数都在基端标架中定义。保留两个标记点，不能只取 Z 轴后重建横向。
    const int id=next("vectorForces");
    auto o=entity(id,displayName(e,"衬套",id));
    o["loadType"]="Bushing";o["bodyId"]=i.body;o["baseBodyId"]=j.body;
    o["markerIId"]=i.id;o["markerJId"]=j.id;
    o["actionPoint"]=point(i.p);o["direction"]=point(j.r.col(2));
    o["stiffness"]=six(k,kt);o["damping"]=six(c,ct);
    o["preloadForce"]=values(f);o["preloadTorque"]=values(t);
    o["applyOffset"]=false;
    if (!near(i.p,j.p)) e.notes<<QStringLiteral("两端按实际间距装配，基端反力矩包含力臂项");
    const Mat relative=j.r.transpose()*i.r;
    if (std::abs(relative(2,2))<1.e-9 && (std::abs(relative(1,2))<1.e-9 || std::abs(relative(0,2))<1.e-9))
        e.issue(QStringLiteral("装配方向使转角投影退化，请检查两个标记点的轴向"));
    add(e,"vectorForces",o);
}

void Mapper::spring(Entry& e,const Marker& i,const Marker& j)
{
    checkFields(e,"SPRING_DAMPER_NAME ADAMS_ID I_MARKER_NAME J_MARKER_NAME STIFFNESS DAMPING PRELOAD DISPLACEMENT_AT_PRELOAD ANGLE_AT_PRELOAD I J K C LENGTH FORCE TORQUE ANGLE NAME COMMENTS");
    checkFlags(e,"TRANSLATIONAL ROTATIONAL");
    const bool rotational=kind(e)=="ROTATIONAL";
    const int id=next("springs");
    auto o=entity(id,displayName(e,rotational?"扭转弹簧":"拉压弹簧",id));
    const double factor=rotational?u.moment()*degree:u.force/u.length;
    o["stiffness"]=scalar(e,"STIFFNESS K")*factor;
    o["damping"]=scalar(e,"DAMPING C")*factor*u.time;
    o["dampingEnabled"]=true;
    o["preload"]=scalar(e,"PRELOAD FORCE TORQUE")*(rotational?u.moment():u.force);
    if (rotational) {
        int joint=-1;
        for (const auto& jnt:objects["joints"]) {
            if (jnt["jointType"]=="Revolute" && jnt["actionBodyId"]==i.body && jnt["baseBodyId"]==j.body)
                joint=joint==-1?jnt["id"].toInt():-2;
        }
        if (joint<0 || !i.r.isApprox(j.r,1e-7)) {e.issue(QStringLiteral("扭簧需要唯一同向且共轴的旋转副"));return;}
        o["springType"]="Torsional";o["jointId"]=joint;
        double angle=0;
        if (!number(field(e,"ANGLE_AT_PRELOAD ANGLE","0"),angle,u.angle))
            e.issue(QStringLiteral("扭簧安装角无效"));
        o["freeValue"]=angle/degree;
    } else {
        ends(o,i,j);
        o["springType"]="BodyPoint";
        const double distance=(i.p-j.p).norm();
        o["installValue"]=distance;
        o["freeValue"]=scalar(e,"DISPLACEMENT_AT_PRELOAD LENGTH",distance/u.length)*u.length;
    }
    if (o["preload"].toDouble()!=0 && o["stiffness"].toDouble()==0)
        e.issue(QStringLiteral("零刚度元件的预载需单独处理"));
    add(e,"springs",o);
}

// 只合并同一轴向速度驱动的一阶状态。状态和力共用一组端点，积分初值独立于安装长度。
bool Mapper::axialFeedback(Entry& force,const QString& key,const QString& velocity,double rest,QJsonObject& spring)
{
    auto* row=equations.value(reference(key),nullptr);
    if (!row) {
        force.issue("找不到唯一的微分方程，请检查状态变量的引用");
        return false;
    }
    if (!row->targets.isEmpty()) {
        force.issue("同一个状态被多个力元引用，不能各自建立独立的积分状态");
        return false;
    }
    checkFields(*row,"IC INITIAL_CONDITION FUNCTION IMPLICIT DIFFERENTIAL_EQUATION_NAME NAME ADAMS_ID COMMENTS");
    checkFlags(*row,{});
    double ic=0,rate=0,equilibrium=rest;
    const auto mode=field(*row,"IMPLICIT","OFF").toUpper();
    if (!QStringList{"OFF","NO","FALSE","0"}.contains(mode) ||
        (row->fields.contains("IC") && row->fields.contains("INITIAL_CONDITION")) ||
        !number(field(*row,"IC INITIAL_CONDITION"),ic)) {
        row->issue("反馈力需要显式的一阶微分方程和唯一的数值初值");
        return false;
    }
    auto rhs=field(*row,"FUNCTION");
    rhs.remove(QRegularExpression("\\s+"));
    static const QRegularExpression equation(
        R"(^(V[RXYZ]\([^()]+\))(?:-([\d.DdEe+\-]+)\*\(DIF\(([^(),]+)\)-([\d.DdEe+\-]+)\))?$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto match=equation.match(rhs);
    if (!match.hasMatch() || match.captured(1).compare(velocity,Qt::CaseInsensitive)!=0 ||
        (!match.captured(2).isEmpty() && (reference(match.captured(3))!=reference(key) ||
        !number(match.captured(2),rate) || rate<0 || !number(match.captured(4),equilibrium)))) {
        row->issue("请核对状态方程的速度、端点和参考系。回归项须引用自身且回归速率非负");
        return false;
    }
    const int id=spring["id"].toInt();
    QJsonObject state{{"initialMm",ic*u.length},{"ratePerS",rate/u.time},
                      {"equilibriumMm",equilibrium*u.length},{"source",row->key},{"forceSource",force.key}};
    spring["axialState"]=state;
    stateForces.insert(reference(force.key),id);
    stateSprings.insert(reference(key),id);
    row->bind("springs",id);
    row->notes<<QStringLiteral("与拉压弹簧共同积分，状态初值 %1 mm，回归速率 %2 s⁻¹").arg(ic*u.length).arg(rate/u.time);
    return true;
}

// 轴向弹簧并联一阶力反馈。源状态单位是力，不能用长度反馈里的初值或速度代替。
bool Mapper::filteredForce(Entry& force,const Marker& i,const Marker& j,const QString& expression)
{
    static const QRegularExpression law(
        R"(^([\d.DdEe+\-]+)\*\((.+)-DM\(([^()]+)\)\)-([\d.DdEe+\-]+)\*VR\(([^()]+)\)([+\-])DIF\(([^(),]+)\)$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto m=law.match(expression);
    if (!m.hasMatch()) return false;
    const auto key=reference(m.captured(7));
    auto* row=equations.value(key,nullptr);
    if (!row || !row->targets.isEmpty()) {
        force.issue("力状态方程缺失、重名或被多个力元同时引用");return true;
    }
    checkFields(*row,"IC INITIAL_CONDITION FUNCTION IMPLICIT DIFFERENTIAL_EQUATION_NAME NAME ADAMS_ID COMMENTS");
    checkFlags(*row,{});
    const auto ai=reference(field(force,"I I_MARKER_NAME")),aj=reference(field(force,"J J_MARKER_NAME"));
    const auto pairOK=[&](const QString& text) {
        const auto args=splitList(text);
        return args.size()==2 && ((reference(args[0])==ai && reference(args[1])==aj) ||
                                  (reference(args[0])==aj && reference(args[1])==ai));
    };
    double stiffness=0,rest=0,damping=0;
    QString formula;
    if (!pairOK(m.captured(3)) || !pairOK(m.captured(5)) || (i.p-j.p).norm()<1.e-9 ||
        !number(m.captured(1),stiffness) || stiffness<0 || !number(m.captured(4),damping) || damping<0 ||
        !compileFormula(m.captured(2),1.,1.,formula,&rest) || rest<0) {
        force.issue("请核对力反馈的端点、刚度、阻尼和自由长度");return true;
    }
    auto rhs=field(*row,"FUNCTION");
    rhs.remove(QRegularExpression("\\s+"));
    static const QRegularExpression decay(
        R"(^-([\d.DdEe+\-]+)\*DIF\(([^(),]+)\)([+\-].+)?$)",QRegularExpression::CaseInsensitiveOption);
    const auto match=decay.match(rhs);
    double rate=0,source=0,initial=0;
    if (!match.hasMatch() || reference(match.captured(2))!=key ||
        !QStringList{"OFF","NO","FALSE","0"}.contains(field(*row,"IMPLICIT","OFF").toUpper()) ||
        !number(match.captured(1),rate) || rate<=0 ||
        row->fields.contains("IC")==row->fields.contains("INITIAL_CONDITION") ||
        !number(field(*row,"IC INITIAL_CONDITION"),initial) ||
        (!match.captured(3).isEmpty() && !compileFormula("0"+match.captured(3),1.,1.,formula,&source))) {
        row->issue("力反馈需要独立初值、正的回归速率和可独立求值的恒定输入");return true;
    }
    const int id=next("springs");
    auto o=entity(id,displayName(force,"回弹与力反馈",id));
    ends(o,i,j);
    o["springType"]="BodyPoint";
    o["stiffness"]=stiffness*u.force/u.length;o["damping"]=damping*u.force*u.time/u.length;
    o["dampingEnabled"]=true;o["freeValue"]=rest*u.length;o["installValue"]=(i.p-j.p).norm();o["preload"]=0.;
    o["axialState"]=QJsonObject{{"quantity","Force"},{"initialN",initial*u.force},{"ratePerS",rate/u.time},
                               {"equilibriumN",source*u.force/rate},{"sign",m.captured(6)=="-"?-1:1},
                               {"source",row->key},{"forceSource",force.key}};
    stateForces.insert(reference(force.key),id);
    stateSprings.insert(key,id);
    row->bind("springs",id);
    row->notes<<QStringLiteral("力状态初值 %1 N，平衡值 %2 N").arg(initial*u.force).arg(source*u.force/rate);
    add(force,"springs",o);
    return true;
}

void Mapper::singleForce(Entry& e,const Marker& i,const Marker& j)
{
    checkFields(e,"SINGLE_COMPONENT_FORCE_NAME TYPE_OF_FREEDOM I_MARKER_NAME J_MARKER_NAME FUNCTION ACTION_ONLY I J ADAMS_ID NAME COMMENTS");
    checkFlags(e,"TRANSLATIONAL ROTATIONAL TRANSLATION ROTATION ACTIONONLY");
    const auto dof=field(e,"TYPE_OF_FREEDOM",kind(e)).toUpper();
    const bool torque=dof.startsWith("ROT");
    const bool unilateral=logical(field(e,"ACTION_ONLY")) || e.flags.contains("ACTIONONLY");
    QString text=field(e,"FUNCTION");
    text.remove(QRegularExpression("\\s+"));
    if (text.isEmpty()) {e.issue(QStringLiteral("载荷函数为空，无法确定数值"));return;}
    if (!torque && measuredSingleForces.contains(reference(e.key))) {
        markerLoad(e,true,unilateral);
        return;
    }
    if (torque) {
        // 常系数相对转角载荷可在同轴、同向且唯一的转副上转为扭簧。
        static const QRegularExpression angular(
            R"(^(.+)\*AZ\(([^,()]+),([^,()]+)\)$)",QRegularExpression::CaseInsensitiveOption);
        const auto angle=angular.match(text);
        if (angle.hasMatch() && !unilateral && reference(angle.captured(2))==reference(field(e,"I I_MARKER_NAME")) &&
            reference(angle.captured(3))==reference(field(e,"J J_MARKER_NAME"))) {
            double coefficient=0;
            QString formula;
            if (compileFormula(angle.captured(1),1.,1.,formula,&coefficient) && coefficient<0.) {
                Entry translated;
                translated.key=e.key;
                translated.variant="ROTATIONAL";
                translated.fields["K"]=QString::number(-coefficient,'g',17);
                translated.fields["C"]="0";
                spring(translated,i,j);
                for (const auto& msg:translated.notes) e.issue(msg);
                e.targets << translated.targets;
                e.issue(QStringLiteral("相对转角负反馈按扭簧处理，请核对运动范围是否跨过角度回绕点"),false);
                return;
            }
        }
        // 仅识别以同一对标架为参考的线性相对扭矩。
        static const QRegularExpression torsion(
            R"(^-([\d.E+\-]+)\*RTOD\*\(AZ\(([^,()]+),([^,()]+)\)-0(?:\.0*)?\*DTOR\)-([\d.E+\-]+)\*RTOD\*WZ\(([^,()]+),([^,()]+),([^,()]+)\)(?:\+0(?:\.0*)?)?$)",
            QRegularExpression::CaseInsensitiveOption);
        const auto match=torsion.match(text);
        double k=0,c=0;
        if (!unilateral && match.hasMatch() && number(match.captured(1),k) && number(match.captured(4),c) &&
            reference(match.captured(2))==reference(field(e,"I I_MARKER_NAME")) &&
            reference(match.captured(3))==reference(field(e,"J J_MARKER_NAME")) &&
            reference(match.captured(5))==reference(match.captured(2)) &&
            reference(match.captured(6))==reference(match.captured(3)) &&
            reference(match.captured(7))==reference(match.captured(3))) {
            Entry translated;
            translated.key=e.key;
            translated.variant="ROTATIONAL";
            translated.fields["K"]=QString::number(k/degree,'g',16);
            translated.fields["C"]=QString::number(c/degree,'g',16);
            spring(translated,i,j);
            for (const auto& msg:translated.notes) e.issue(msg);
            for (const auto& item:translated.targets) e.targets << item;
            if (e.level==Level::Recorded && !e.targets.isEmpty()) e.level=Level::Imported;
        } else {
            if (!unilateral && !i.r.col(2).isApprox(j.r.col(2),1.e-7)) {
                e.issue(QStringLiteral("作用与反作用转矩的标记点轴线必须同向平行"));return;
            }
            const int id=next("scalarTorques");
            auto o=entity(id,displayName(e,"两点转矩",id));
            // 原生标量载荷将 B 端视作受力侧，A 端为参考侧。
            ends(o,j,i);
            o["axisMode"]=2;o["fixedAxis"]=point(Vec::UnitZ());o["actionOnly"]=unilateral;
            double value=0;
            QString expression;
            if (number(text,value)) o["magnitude"]=value*u.moment();
            else if (compileFormula(text,u.time,u.moment(),expression)) {
                o["magnitude"]=0.;o["torqueFunction"]=expression;
            } else {e.issue(QStringLiteral("转矩表达式需要核对转轴、角速度和加载端"));return;}
            add(e,"scalarTorques",o);
        }
        return;
    }
    // 指定分量只在确有同向平移导向时等于距离，避免用绳长替换一般的投影。
    if (!unilateral && filteredForce(e,i,j,text)) return;
    const auto argI=reference(field(e,"I I_MARKER_NAME")),argJ=reference(field(e,"J J_MARKER_NAME"));
    QJsonObject function;
    QString input;
    if (!unilateral && tableCall(e,text,u.force,function,input)) {
        // 两点的距离与分离速度均与端点先后次序无关，力的作用端按原始定义保留。
        static const QRegularExpression measure(R"(\b(DM|VR)\s*\(([^()]+)\))",QRegularExpression::CaseInsensitiveOption);
        auto matches=measure.globalMatch(input);
        QString expression;
        int start=0;
        while (matches.hasNext()) {
            const auto hit=matches.next();
            const auto args=splitList(hit.captured(2));
            const bool aligned=args.size()==2 && ((reference(args[0])==argI && reference(args[1])==argJ) ||
                                                  (reference(args[1])==argI && reference(args[0])==argJ));
            if (!aligned) {e.issue("两点曲线力的距离或速度必须引用当前两端");return;}
            const bool velocity=hit.captured(1).toUpper()=="VR";
            const auto factor=velocity?u.time/u.length:1./u.length;
            expression+=input.mid(start,hit.capturedStart()-start)+(velocity?"(v*(":"(x*(")+QString::number(factor,'g',17)+"))";
            start=hit.capturedEnd();
        }
        expression+=input.mid(start);
        QString x;
        static const QRegularExpression bare(R"(\b[xv]\b)",QRegularExpression::CaseInsensitiveOption);
        auto raw=input;
        raw.remove(measure);
        if (raw.contains(bare) || !compileFormula(expression,u.time,1.,x,nullptr,true) || (i.p-j.p).norm()<1.e-10) {
            e.issue("请核对两点初始间距和曲线横坐标，支持时间、两点距离与分离速度");return;
        }
        function["abscissa"]=x;
        const int id=next("springs");
        auto o=entity(id,displayName(e,"两点曲线力",id));
        ends(o,i,j);o["springType"]="BodyPoint";
        o["stiffness"]=0.;o["damping"]=0.;o["dampingEnabled"]=false;
        o["installValue"]=(i.p-j.p).norm();o["freeValue"]=(i.p-j.p).norm();o["preload"]=0.;
        o["tableFunction"]=function;
        add(e,"springs",o);
        stateForces.insert(reference(e.key),id);
        return;
    }
    static const QRegularExpression law(
        R"(^-([\d.E+\-]+)\*\(D(IF|[MXYZ])\(([^()]+)\)-([\d.E+\-]+)\)-([\d.E+\-]+)\*V([RXYZ])\(([^()]+)\)(?:\+0(?:\.0*)?)?$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto match=law.match(text);
    double k=0,length=0,c=0;
    if (!unilateral && match.hasMatch() && number(match.captured(1),k) &&
        number(match.captured(4),length) && number(match.captured(5),c)) {
        const bool feedback=match.captured(2).toUpper()=="IF";
        const auto pos=splitList(match.captured(feedback?7:3));
        const auto vel=splitList(match.captured(7));
        const QString axis=feedback && match.captured(6).toUpper()=="R"?"M":match.captured(feedback?6:2).toUpper();
        const auto samePair=[&](const QStringList& a) {
            return a.size()>=2 && reference(a[0])==argI && reference(a[1])==argJ;
        };
        const bool radial=axis=="M" && match.captured(6).toUpper()=="R" && pos.size()==2 && vel.size()==2;
        bool guided=false;
        if (pos.size()==3 && vel.size()==3 && pos==vel && axis!="M" && axis==match.captured(6).toUpper()) {
            auto* ref=findMarker(e,pos[2]);
            if (!ref) return;
            const Vec dir=ref->r.col(QString("XYZ").indexOf(axis));
            const auto slides=[&](int body) {
                if (rigidReference(parts,body)) return true;
                for (const auto& joint:objects["joints"]) {
                    const int a=joint["actionBodyId"].toInt(),b=joint["baseBodyId"].toInt();
                    if (joint["jointType"]!="Translational" || (a!=body && b!=body) ||
                        !rigidReference(parts,a==body?b:a)) continue;
                    const auto ax=joint["axis"].toObject();
                    if (dir.cross(Vec(ax["x"].toDouble(),ax["y"].toDouble(),ax["z"].toDouble())).norm()<1e-8)
                        return true;
                }
                return false;
            };
            guided=slides(i.body) && slides(j.body) && slides(ref->body) && (i.p-j.p).dot(dir)>0 &&
                        (i.p-j.p).cross(dir).norm()<1e-6;
        }
        if ((radial || guided) && samePair(pos) && samePair(vel) && length>=0 && k>=0 && c>=0) {
            const int id=next("springs");
            auto o=entity(id,displayName(e,"拉压弹簧",id));
            ends(o,i,j);o["springType"]="BodyPoint";
            o["stiffness"]=k*u.force/u.length;o["damping"]=c*u.force*u.time/u.length;
            o["dampingEnabled"]=true;o["freeValue"]=length*u.length;
            o["installValue"]=(i.p-j.p).norm();o["preload"]=0;
            if (feedback) {
                const auto velocity="V"+match.captured(6)+"("+match.captured(7)+")";
                if (!axialFeedback(e,match.captured(3),velocity,length,o)) {
                    e.issue("反馈力无法绑定微分方程，请先核对状态定义");
                    return;
                }
                if (guided) {
                    auto state=o["axialState"].toObject();
                    state["direction"]=point((i.p-j.p).normalized());
                    o["axialState"]=state;
                }
            }
            if (guided) e.issue(QStringLiteral("按同轴移动的轴向弹簧转换，适用于两端不越过彼此的行程"),false);
            add(e,"springs",o);
            return;
        }
    }
    // 只拉无阻尼绳。MAX 必须明确存在，普通弹簧和双向力绝不能靠名称提升为线缆。
    static const QRegularExpression rope(
        R"(^-([\d.E+\-]+)\*MAX\(0(?:\.0*)?,DM\(([^,()]+),([^,()]+)\)-([\d.E+\-]+)\)$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto cable=rope.match(text);
    if (!unilateral && cable.hasMatch() && number(cable.captured(1),k) && k>0 &&
        reference(cable.captured(2))==argI && reference(cable.captured(3))==argJ &&
        number(cable.captured(4),length) && length>0) {
        const int id=next("tensionCables");
        auto o=entity(id,displayName(e,"只拉绳索",id));
        ends(o,i,j);
        o["preloadMode"]="FreeLength";o["freeLength"]=length*u.length;
        o["stiffness"]=k*u.force/u.length;o["damping"]=0;o["engagementWidth"]=0;
        add(e,"tensionCables",o);
        return;
    }
    const int id=next("scalarForces");
    auto o=entity(id,displayName(e,unilateral?"单向力":"两点力",id));
    if (unilateral) {
        // 单向施力跟随 J 标记点的局部 Z 轴，与两点连线无关。
        ends(o,j,i);
        o["directionMode"]=2;
        o["fixedDirection"]=point(Vec::UnitZ());
    } else {
        ends(o,i,j);
        o["directionMode"]=0;
        if (near(i.p,j.p)) {e.issue(QStringLiteral("两点重合，无法确定作用反作用力方向"));return;}
    }
    o["actionOnly"]=unilateral;
    const auto amount=field(e,"FUNCTION");
    const double scale=unilateral?u.force:-u.force;
    double magnitude=0;
    QString translated;
    if (number(amount,magnitude)) o["magnitude"]=magnitude*scale;
    else if (compileFormula(amount,u.time,scale,translated)) {
        o["magnitude"]=0.;o["forceFunction"]=translated;
    } else {
        // 运动量在当前迭代位姿求值。单端力不在参考体上产生负载。
        markerLoad(e,true,unilateral);
        return;
    }
    add(e,"scalarForces",o);
}

void Mapper::contact(Entry& e)
{
    checkFields(e,"CONTACT_NAME ADAMS_ID NAME I_GEOMETRY_NAME J_GEOMETRY_NAME IGEOM JGEOM STIFFNESS DAMPING EXPONENT DMAX COULOMB_FRICTION MU_STATIC MU_DYNAMIC STICTION_TRANSITION_VELOCITY FRICTION_TRANSITION_VELOCITY STICTION MAX_STICTION_DEFORMATION COMMENTS");
    checkFlags(e,"IMPACT");
    const auto key=reference(e.key);
    if (key.isEmpty() || contacts.contains(key)) {
        e.issue(QStringLiteral("接触名称缺失或重复"));return;
    }
    const auto sticking=field(e,"STICTION","off").toLower();
    if (sticking!="off" && sticking!="no") {
        e.issue(QStringLiteral("带粘着历史的接触需要独立摩擦状态，请补充等价接触定义"));return;
    }
    if (e.fields.contains("MAX_STICTION_DEFORMATION"))
        e.notes << QStringLiteral("未启用粘着，粘着变形限值不参与受力");
    const auto a=shapes.constFind(reference(field(e,"I_GEOMETRY_NAME IGEOM")));
    const auto b=shapes.constFind(reference(field(e,"J_GEOMETRY_NAME JGEOM")));
    if (a==shapes.cend() || b==shapes.cend() || a->body==b->body) {
        e.issue(QStringLiteral("需要两个不同部件上的接触形体，请检查引用几何"));
        return;
    }
    const auto form=[&](const Shape& s)->QJsonObject {
        if (s.kind=="SPHERE")
            return {{"kind","Sphere"},{"center",point(s.frame.p)},{"radius",s.size[0]}};
        if (s.kind=="BOX") {
            const Mat rotation=s.frame.r.cwiseAbs();
            if ((rotation.array().round()-rotation.array()).abs().maxCoeff()<1e-7)
                return {{"kind","Box"},{"center",point(s.frame.p)},{"size",point(rotation*s.size)}};
        }
        return {};
    };
    const int id=next("contacts");
    auto o=entity(id,displayName(e,"接触",id));
    o["contactType"]="CADContact";
    o["actionBodyId"]=a->body;o["baseBodyId"]=b->body;
    const double exponent=scalar(e,"EXPONENT",0,true);
    const double damping=scalar(e,"DAMPING",0,true)*u.force*u.time/u.length;
    const double dmax=scalar(e,"DMAX",0,true)*u.length;
    const double k=scalar(e,"STIFFNESS",0,true)*u.force/std::pow(u.length,exponent);
    if (!(exponent>0 && k>0 && std::isfinite(k) && damping>=0 && dmax>0))
        e.issue(QStringLiteral("请核对刚度、指数、阻尼和阻尼渐入深度"));
    o["stiffness"]=k;o["forceExponent"]=exponent;o["materialDamping"]=damping;o["penetrationDepth"]=dmax;
    const auto action=form(a.value()),base=form(b.value());
    if (!action.isEmpty() && !base.isEmpty()) {
        o["analyticContact"]=QJsonObject{{"actionShape",action},{"baseShape",base},
            {"normalDampingRate",0},{"tangentialStiffness",k*.25},{"tangentialDampingRate",0},{"collisionMargin",0.}};
    } else {
        // 当前网格接触以运动体为单位。若存在同体其他外形，不能扩大接触范围。
        if (partShapes.value(a->body).size()!=1 || partShapes.value(b->body).size()!=1) {
            e.issue(QStringLiteral("指定接触面只覆盖运动体的部分外形，请分别确认接触区域"));
            return;
        }
        o["geometryMode"]="ExactMesh";
        e.issue(QStringLiteral("按选定外形的三角网格接触，请复核接触位置、法向和峰值"),false);
    }
    // 接触面板中的阻尼就是实际采用值，避免隐藏的常值曲线覆盖后续编辑。
    o["normalLaw"]="PowerStep";
    o["outputResultants"]=true;
    const auto friction=field(e,"COULOMB_FRICTION","off").toLower();
    const bool frictionOn=friction!="off" && friction!="none" && friction!="no";
    o["frictionEnabled"]=frictionOn;
    o["staticFriction"]=scalar(e,"MU_STATIC",0,frictionOn);
    o["dynamicFriction"]=scalar(e,"MU_DYNAMIC",0,frictionOn);
    if (frictionOn) {
        if (friction!="on" && friction!="yes" && friction!="coulomb") {
            e.issue(QStringLiteral("接触摩擦启用范围需要单独设置，请核对静平衡和瞬态工况"));return;
        }
        const double vs=scalar(e,"STICTION_TRANSITION_VELOCITY",0,true)*u.length/u.time;
        const double vd=scalar(e,"FRICTION_TRANSITION_VELOCITY",0,true)*u.length/u.time;
        if (o["staticFriction"].toDouble()<0 || o["dynamicFriction"].toDouble()<0 || !(vs>0 && vd>vs))
            e.issue(QStringLiteral("请核对摩擦系数。静摩擦过渡速度应为正，动摩擦过渡速度应更大"));
        o["frictionLaw"]="SmoothCoulomb";
        o["stictionVelocity"]=vs;
        o["frictionVelocity"]=vd;
    }
    contacts[key]=id;
    add(e,"contacts",o);
}

void Mapper::buildForces()
{
    static const QRegularExpression measured(R"(\bSFORCE\s*\(\s*([^,()]+),)",QRegularExpression::CaseInsensitiveOption);
    for (const auto* r:rows) {
        if (r->type!="GFORCE" && r->type!="VFORCE" && r->type!="VTORQUE" && r->type!="SFORCE") continue;
        for (const auto& value:r->fields) {
            auto it=measured.globalMatch(value);
            while (it.hasNext()) measuredSingleForces.insert(reference(it.next().captured(1).trimmed()));
        }
    }
    for (auto* p:rows) if (p->type=="DIFF") {
        const auto key=reference(p->key);
        if (equations.contains(key)) {
            p->issue("微分方程重名，无法确定所引用的状态");
            equations[key]=nullptr;
        } else equations.insert(key,p);
    }
    for (auto* p:rows) {
        auto& e=*p;
        if (e.type=="FIELD") {matrixField(e);continue;}
        if (e.type=="VFORCE" || e.type=="VTORQUE" || e.type=="GFORCE") {markerLoad(e);continue;}
        if (e.type=="CONTACT") {contact(e);continue;}
        if (e.type!="SFORCE" && e.type!="SPRINGDAMPER" && e.type!="BUSHING") continue;
        Marker *i,*j;
        if (!pair(e,i,j)) continue;
        if (e.type=="BUSHING") bushing(e,*i,*j);
        else if (e.type=="SPRINGDAMPER") spring(e,*i,*j);
        else singleForce(e,*i,*j);
    }
    // 等所有源力元都建立后再解析引用。允许先写接收力，后写被测量的力。
    auto& loads=measuredLoadIds;
    for (auto it=loadOwners.cbegin();it!=loadOwners.cend();++it) {
        const auto key=it.value()->type+"|"+reference(it.value()->key);
        loads.insert(key,loads.contains(key)?-1:it.key());
    }
    for (auto& load:objects["markerLoads"]) {
        auto parts=load.value("components").toArray();
        for (int n=0;n<parts.size();++n) {
            auto component=parts.at(n).toObject();
            auto inputs=component.value("inputs").toArray();
            for (int j=0;j<inputs.size();++j) {
                auto binding=inputs.at(j).toObject();
                if (!binding.contains("sourceKey")) continue;
                const auto key=binding.take("sourceKey").toString();
                const auto id=loads.value(key,-1);
                auto* row=loadOwners.value(load.value("id").toInt(),nullptr);
                if (id<0 && row) row->issue(QStringLiteral("未找到唯一的载荷输入 %1，请核对名称、类型及停用状态")
                    .arg(shortName(key.section('|',1)).left(120)));
                binding["sourceId"]=id;
                inputs[j]=binding;
            }
            component["inputs"]=inputs;
            parts[n]=component;
        }
        load["components"]=parts;
    }
}
} // namespace MxMotionExt::Migration
