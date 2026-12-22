#pragma execution_character_set("utf-8")
#include "TrialAircraftSystemsRig.h"
#include "TrialPanels.h"
#include "TrialAssembly.h"
#include "MxMotionGeometry.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mViewTreeFunction.h"
#include "mBrowserWindow.h"
#include "mTreeView.h"
#include "NativePhysicalInput.h"
#include "UiMetrics.h"
#include <BRep_Builder.hxx>
#include <BRepBndLib.hxx>
#include <BRepGProp.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Compound.hxx>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QSignalBlocker>
#include <algorithm>
#include <cmath>
#include <limits>

namespace MxMotionExt::Trial::Fleet {
namespace {
using Doc=MotionOcc::NativeMotionDocument;
struct XYZ {
    double x=0,y=0,z=0;
    XYZ operator-(XYZ q) const{return {x-q.x,y-q.y,z-q.z};}
    XYZ operator+(XYZ q) const{return {x+q.x,y+q.y,z+q.z};}
    XYZ operator*(double k) const{return {x*k,y*k,z*k};}
    double dot(XYZ q) const{return x*q.x+y*q.y+z*q.z;}
    double length() const{return std::sqrt(dot(*this));}
    XYZ unit() const{return *this*(1./std::max(1.e-12,length()));}
    QJsonObject json() const{return {{"x",x},{"y",y},{"z",z}};}
};
XYZ xyz(const QJsonValue& v) {
    auto p=v.toObject();return {p["x"].toDouble(),p["y"].toDouble(),p["z"].toDouble()};
}
XYZ axis(const QJsonObject& j){return xyz(j["axis"]).unit();}
XYZ origin(const QJsonObject& j){return xyz(j["origin"]);}
int action(const QJsonObject& j){return j["actionBodyId"].toInt(-1);}
int base(const QJsonObject& j){return j["baseBodyId"].toInt(-1);}
int other(const QJsonObject& j,int body) {
    return action(j)==body?base(j):base(j)==body?action(j):-1;
}
QString label(const QJsonObject& row){return row["name"].toString().trimmed();}
bool enabled(const QJsonObject& row){return !row.isEmpty() && row["enabled"].toBool(true);}
bool isWheel(const QString& name) {
    static const QRegularExpression tire("wheel|tire|tyre|机轮|轮毂|轮胎",QRegularExpression::CaseInsensitiveOption);
    return tire.match(name).hasMatch();
}
bool problem(QString& why,const QString& s){why=s;return false;}
bool sane(double value,double lo,double hi){return value>=lo && value<=hi;}
int wheelBody(const Doc& src,const Connection& c,int j){return other(src.entity("joints",j),c.bogie);}
QVector<int> occurrence(const QJsonObject& part) {
    static const QRegularExpression number("[0-9]+");
    auto it=number.globalMatch(part["occurrence"].toString());
    QVector<int> path;
    while(it.hasNext())path<<it.next().captured().toInt();
    return path;
}
QByteArray sha(const QString& file) {
    QFile f(file);
    QCryptographicHash h(QCryptographicHash::Sha256);
    if(!f.open(QFile::ReadOnly)||!h.addData(&f))return {};
    return h.result().toHex();
}
struct Part {
    TopoDS_Shape solid;
    XYZ centroid;
    QString title;
    double volume=0;
};
struct Component {
    int source=-1;
    QString name;
    QVector<Part> solids;
    XYZ center,extent,axis,cadCenter;
    double radius=0,mass=0;
};
struct Collected {
    QVector<Component> bodies;
    XYZ piston,pivot;
    double zMin=0;
};
// 先由原交换表解析引用，再核验实物质心与轮轴。老文件的部件号可能与几何出现序号不同。
bool collect(const Doc& doc,const QString& cad,const Rig& rig,Collected& result,QString& error,
             const std::shared_ptr<std::atomic_bool>& cancel) {
    auto stop=[&]{return cancel && cancel->load();};
    const auto& c=rig.connection;
    const auto gx=doc.root.value("geometryExchange").toObject();
    if(!QFileInfo(cad).isFile())return problem(error,"找不到原 STEP，请先保存带配套几何的运动工程。");
    const auto digest=sha(cad);
    if(digest.isEmpty())return problem(error,"原 STEP 读取失败。");
    const auto claimed=gx["sha256"].toString().toLatin1().toLower();
    if(!claimed.isEmpty() && digest!=claimed)return problem(error,"原 STEP 已变化，请重新导入并确认装配关系。");
    const bool ordered=gx["instanceOrder"].toString()=="step";
    QVector<QJsonObject> parts;
    for(auto q:gx["parts"].toArray())parts.push_back(q.toObject());
    if(parts.isEmpty())return problem(error,"缺少 STEP 实例清单，请另存当前装配后重新打开。");
    if(!ordered) {
        for(auto& part:parts)if(occurrence(part).isEmpty())return problem(error,"旧装配缺少零件实例位置，请重新导出。");
        std::sort(parts.begin(),parts.end(),[](const auto& a,const auto& b){
            const auto u=occurrence(a),v=occurrence(b);
            return std::lexicographical_compare(u.begin(),u.end(),v.begin(),v.end());
        });
        for(int j=1;j<parts.size();++j)if(occurrence(parts[j-1])==occurrence(parts[j]))
            return problem(error,"装配实例位置重复，无法确定轮组几何。");
    }
    QMap<int,int> ordinal;
    for(int j=0;j<parts.size();++j) {
        int id=parts[j]["partId"].toInt(-1);
        if(id<0 || ordinal.contains(id))return problem(error,"零件实例不唯一。");
        ordinal[id]=j+1;
    }
    QMap<int,QVector<int>> bound;
    for(auto b:gx["bindings"].toArray()) {
        const auto obj=b.toObject();const int id=obj["bodyId"].toInt(-1);
        for(auto part:obj["partIds"].toArray())bound[id]<<ordinal.value(part.toInt(-1),-1);
    }
    if(!ordered && (!doc.root.value("assemblyOffsets").toArray().isEmpty() ||
                    !doc.root.value("assemblyPositions").toArray().isEmpty()))
        return problem(error,"请将当前装配位置另存为带实例信息的 STEP 和运动方案后重开。");
    if(stop())return problem(error,"已取消。");
    MxGeo::MxAssemblyDocument assembly;
    if(!assembly.load(cad,doc,error,false))return false;
    if(ordered && int(assembly.instances.size())!=parts.size())
        return problem(error,"几何实例数量与装配清单不一致。");
    result.piston=origin(doc.entity("joints",c.strut));
    result.pivot=origin(doc.entity("joints",c.beam));
    result.zMin=std::numeric_limits<double>::max();
    QSet<int> used;
    QVector<int> ids{c.upper,c.lower,c.bogie};
    for(int j:c.axles)ids<<wheelBody(doc,c,j);
    for(int i=0;i<ids.size();++i) {
        if(stop())return problem(error,"已取消。");
        auto row=doc.entity("bodies",ids[i]);
        const QString original=label(row);
        Component body;
        body.source=ids[i];
        auto list=bound.value(body.source);
        if(list.isEmpty() && doc.stepInstanceBindings)list=doc.bodyPartBindings.value(body.source);
        if(list.isEmpty())return problem(error,original+" 未关联几何，请重新选择零件。");
        Bnd_Box box;
        double total=0;
        for(int id:list) {
            if(used.contains(id))return problem(error,original+" 与其他构件重复绑定了同一实体。");
            const auto* node=id>0?assembly.node(uint32_t(id)):nullptr;
            if(!node || id>parts.size())return problem(error,original+" 的几何引用已失效。");
            used.insert(id);
            TopoDS_Shape shape=node->shape;
            if(!node->worldTransform.isIdentity()) {
                auto& w=node->worldTransform;
                gp_Trsf t;
                t.SetValues(w(0,0),w(0,1),w(0,2),w(0,3),w(1,0),w(1,1),w(1,2),w(1,3),
                            w(2,0),w(2,1),w(2,2),w(2,3));
                shape=BRepBuilderAPI_Transform(shape,t,true).Shape();
            }
            int count=0;
            for(TopExp_Explorer it(shape,TopAbs_SOLID);it.More();it.Next()) {
                GProp_GProps props;BRepGProp::VolumeProperties(it.Current(),props);
                const auto pt=props.CentreOfMass();
                Part part{it.Current(),{pt.X(),pt.Y(),pt.Z()},label(parts[id-1]),std::abs(props.Mass())};
                if(!sane(part.volume,1e-6,1e15))return problem(error,original+" 的实体体积无效。");
                body.solids.push_back(part);
                BRepBndLib::AddOptimal(it.Current(),box,false,false);
                body.center=body.center+part.centroid*part.volume;total+=part.volume;++count;
            }
            if(!count)return problem(error,original+" 仅含曲面，无法建立试验质量。");
        }
        body.center=body.center*(1./total);body.cadCenter=body.center;
        double x0,y0,z0,x1,y1,z1;box.Get(x0,y0,z0,x1,y1,z1);
        body.extent={x1-x0,y1-y0,z1-z0};
        if((!ordered || !row["isCustomMassProps"].toBool()) &&
           (body.center-xyz(row["centerOfMass"])).length()>std::max(.5,body.extent.length()*.0005))
            return problem(error,original+" 的实体质心与原运动体不符，请重新核对绑定。");
        body.mass=i==0?rig.upper_kg:i==1?rig.lower_kg:i==2?rig.bogie_kg:rig.wheel_kg;
        if(i<3)body.name=QStringList{"外筒与等效配重","内筒","转向架"}[i];
        else {
            const auto j=doc.entity("joints",c.axles.at(i-3));
            body.axis=axis(j);const auto o=origin(j);
            // 沿轴向投影到几何中面，原关节可能记录在轴端。
            const auto middle=XYZ{.5*(x0+x1),.5*(y0+y1),.5*(z0+z1)};
            body.center=o+body.axis*body.axis.dot(middle-o);
            const double radial=std::hypot(body.axis.x,body.axis.y);
            if(std::abs(body.axis.z)>.002 || std::abs(body.axis.y)<.999 ||
               radial<.999 || (body.center-middle).length()>std::max(.5,body.extent.z*.005) ||
               std::abs(body.extent.x-body.extent.z)>.03*body.extent.z || body.extent.y>body.extent.z)
                return problem(error,original+" 的轮轴未穿过轮心或轮廓不符。请选用沿机身横向的轮轴。");
            body.radius=.5*body.extent.z;
            if(!sane(body.radius,30.,3000.))return problem(error,original+" 的轮胎半径超出适用范围。");
            result.zMin=std::min(result.zMin,body.center.z-body.radius);
            body.name=original;
        }
        result.bodies<<body;
    }
    if(sha(cad)!=digest)return problem(error,"读取期间原几何已改变，未建立台架。");
    return true;
}
}  // namespace

QVector<Connection> candidates(const Doc& doc) {
    QVector<Connection> out;
    auto joints=doc.collection("joints");
    for(const auto& v:joints) {
        auto slide=v.toObject();const auto type=slide["jointType"].toString();
        if(!enabled(slide) || (type!="Cylindrical" && type!="Translational") || std::abs(axis(slide).z)<.999)continue;
        for(int lower:{action(slide),base(slide)})for(auto row:joints) {
            auto rocker=row.toObject();
            if(!enabled(rocker) || rocker["jointType"].toString()!="Revolute" || std::abs(axis(rocker).y)<.999)continue;
            int bogie=other(rocker,lower);
            if(bogie<0 || bogie==other(slide,lower) || origin(slide).z-origin(rocker).z<=10)continue;
            Connection c;
            c.lower=lower;c.upper=other(slide,lower);c.bogie=bogie;
            c.strut=slide["id"].toInt(-1);c.beam=rocker["id"].toInt(-1);
            c.caption=label(doc.entity("bodies",c.upper))+" → "+label(doc.entity("bodies",c.lower))+" → "+label(doc.entity("bodies",bogie));
            QVector<int> named;
            for(auto axle:joints) {
                auto j=axle.toObject();
                const auto pin=j["jointType"].toString();
                int id=other(j,bogie);
                if(id<0 || id==c.lower || id==c.upper || !enabled(j) || (pin!="Fixed" && pin!="Revolute") ||
                   std::abs(axis(j).y)<.999 || std::abs(axis(j).z)>.002)continue;
                auto b=doc.entity("bodies",id);if(!enabled(b) || b["isFixed"].toBool())continue;
                auto x=xyz(b["centerOfMass"])-origin(j);
                if((x-axis(j)*x.dot(axis(j))).length()>10 && !b["isCustomMassProps"].toBool())continue;
                const int code=j["id"].toInt(-1);
                c.axles<<code;
                if(isWheel(label(b)+" "+label(j)))named<<code;
            }
            if(!named.isEmpty())c.axles=named;
            if(c.axles.isEmpty())continue;
            for(int j:c.axles)if(doc.entity("joints",j)["jointType"].toString()=="Fixed")++c.fixed;
            for(auto drive:doc.collection("drives"))if(enabled(drive.toObject()))++c.driveCount;
            out<<c;
        }
    }
    std::stable_sort(out.begin(),out.end(),[](const Connection& a,const Connection& b){return a.axles.size()>b.axles.size();});
    return out;
}
bool verifyRig(const Doc& doc,const Rig& r,QString& error) {
    const auto& c=r.connection;
    auto slide=doc.entity("joints",c.strut),beam=doc.entity("joints",c.beam);
    const auto length=origin(slide)-origin(beam);
    const auto kind=slide["jointType"].toString();
    if(!enabled(slide) || !enabled(beam) || other(slide,c.upper)!=c.lower ||
       other(beam,c.lower)!=c.bogie || (kind!="Cylindrical" && kind!="Translational") ||
       beam["jointType"].toString()!="Revolute" || std::abs(axis(slide).z)<.999 || std::abs(axis(beam).y)<.999)
        return problem(error,"请选择相连的垂直支柱和横向轮架铰。");
    if(length.z<=r.law.maxStroke_m*1000 || std::hypot(length.x,length.y)>std::max(.5,length.z*.002))
        return problem(error,"上下支柱安装点未对中，或全伸长度小于额定行程。");
    if(!sane(r.upper_kg,10,300000) || !sane(r.lower_kg,1,10000) || !sane(r.bogie_kg,1,20000) ||
       !sane(r.wheel_kg,1,5000))return problem(error,"请为外筒、内筒、转向架和每个机轮指定有效质量。");
    if(!sane(r.gap_mm,0,2000) || !sane(r.sink_m_s,0,15) || !sane(r.stiffness_N_mm,10,1.e5) ||
       !sane(r.step_s,1e-5,.001) || !sane(r.duration_s,.01,10) || r.duration_s/r.step_s>50000)
        return problem(error,"请核对离地间隙、下沉速度、径向刚度、时长和步长。单次不超过五万步。");
    if(auto e=sys::validateOleo(r.law,r.strut))return problem(error,text(e.message));
    if(!QSet<int>{1,2,4,6}.contains(c.axles.size()))return problem(error,"请选择一个、两个、四个或六个机轮。");
    QSet<int> bodies{c.upper,c.lower,c.bogie};
    if(bodies.size()!=3)return problem(error,"外筒、内筒和轮架应为不同运动体。");
    for(int j:c.axles) {
        auto pin=doc.entity("joints",j);
        int id=wheelBody(doc,c,j);
        auto type=pin["jointType"].toString();
        if(!enabled(pin) || (type!="Fixed" && type!="Revolute") || std::abs(axis(pin).y)<.999 || id<0 || bodies.contains(id))
            return problem(error,"机轮或轮轴重用、失效或方向错误，请核对选择。");
        bodies.insert(id);
    }
    for(int id:bodies) {
        auto body=doc.entity("bodies",id);
        if(!enabled(body) || body["isFixed"].toBool())
            return problem(error,label(body)+" 已固定、停用或移除，请先检查运动体。");
        for(auto flex:doc.collection("autoFlexes"))if(flex.toObject()["bodyId"].toInt(-1)==id && enabled(flex.toObject()))
            return problem(error,label(body)+" 为柔性体，请选用刚性原件建立落震台。");
    }
    // 台架需要独立的约束和初始条件。用户确认替换的是副本上的试验边界。
    if(!r.replaceLoads)return problem(error,"请确认在副本中使用独立导向、自由轮轴和试验质量。");
    error.clear();return true;
}
namespace {
QJsonArray inertia(const Component& b) {
    auto size=b.extent;
    if(b.radius>0) {
        const double y=b.mass*b.radius*b.radius*.5;
        const double x=.5*y+b.mass*size.y*size.y/12;
        return {x,y,x,0.,0.,0.};
    }
    const auto k=b.mass/12;
    return {k*(size.y*size.y+size.z*size.z),k*(size.x*size.x+size.z*size.z),
            k*(size.x*size.x+size.y*size.y),0.,0.,0.};
}
QJsonObject joint(int id,const QString& name,const char* kind,int actor,int baseBody,XYZ point,XYZ unit) {
    return {{"id",id},{"name",name},{"jointType",QString::fromLatin1(kind)},{"actionBodyId",actor},
            {"baseBodyId",baseBody},{"origin",point.json()},{"axis",unit.json()}};
}
QJsonObject marker(int id,const QString& name,int body,XYZ point) {
    return {{"id",id},{"name",name},{"bodyId",body},{"enabled",true},{"localPosition",point.json()},
            {"localRotation",QJsonObject{{"w",1.},{"x",0.},{"y",0.},{"z",0.}}},{"size",18.}};
}
bool writeRig(const Rig& rig,const Collected& input,const QString& directory,Built& built,QString& error) {
    QDir out(directory);
    const QString cad="落震台.step",file="落震台.motion.json";
    BRep_Builder builder;TopoDS_Compound shape;builder.MakeCompound(shape);
    QJsonArray parts,bindings,bodies,joints,markers,contacts,sensors;
    auto add=[&](const Component& c,bool fixed) {
        QJsonArray ids,names;
        const int n=bodies.size()+1;
        auto color=fixed?QJsonArray{153,169,181}:n==2?QJsonArray{91,136,174}:n==3?QJsonArray{167,182,192}:
                                     n==4?QJsonArray{93,113,135}:QJsonArray{48,58,67};
        for(const auto& part:c.solids) {
            const int id=parts.size()+1;
            QString name=part.title.isEmpty()?c.name:part.title;
            auto paint=color;
            if(c.radius>0) {
                Bnd_Box box;BRepBndLib::AddOptimal(part.solid,box,false,false);
                if(box.CornerMax().Z()-box.CornerMin().Z()<1.7*c.radius)paint=QJsonArray{179,191,202};
            }
            builder.Add(shape,part.solid);ids.append(id);names.append(name);
            parts.append(QJsonObject{{"partId",id},{"name",name},{"occurrence",QString::number(id)},
                {"sourcePose",QJsonArray{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}},{"color",paint},
                {"centroidMm",part.centroid.json()},{"volumeMm3",part.volume}});
        }
        bindings.append(QJsonObject{{"bodyId",n},{"partIds",ids}});
        bodies.append(QJsonObject{{"id",n},{"name",c.name},{"isFixed",fixed},{"isCustomMassProps",true},
            {"geoEntityIds",ids},{"geoEntityNames",names},{"mass",c.mass},{"centerOfMass",c.center.json()},
            {"initialVelocity",XYZ{0,0,fixed?0.:-rig.sink_m_s*1000}.json()},{"inertiaConvention","tensor"},
            {"inertia",inertia(c)}});
    };
    const double ground=input.zMin-rig.gap_mm;
    auto pivot=input.pivot;
    double dx=0,dy=0;
    for(int i=3;i<input.bodies.size();++i) {
        const auto& c=input.bodies[i];
        dx=std::max(dx,std::abs(c.center.x-pivot.x)+1.5*c.radius);
        dy=std::max(dy,std::abs(c.center.y-pivot.y)+c.radius);
    }
    const auto size=XYZ{2*dx,2*dy,std::max(50.,.035*dx)};
    const auto p0=XYZ{pivot.x,pivot.y,ground-size.z*.5};
    Component floor;floor.center=p0;floor.extent=size;floor.mass=1000.;floor.name="承载台面";
    auto block=BRepPrimAPI_MakeBox(gp_Pnt(p0.x-dx,p0.y-dy,ground-size.z),size.x,size.y,size.z).Shape();
    floor.solids.push_back({block,p0,"落震承载台面",size.x*size.y*size.z});add(floor,true);
    for(const auto& c:input.bodies)add(c,false);
    built.solids=parts.size();
    if(!MxMotionCore::writeMotionStep(shape,out.filePath(cad),error))return false;
    // 转换后的 STEP 再按实体顺序回读，确保重复轮组没有发生实例错排。
    TopoDS_Shape reopened;
    if(!MxMotionCore::readMotionStep(out.filePath(cad),reopened,error,false))return false;
    int ordinal=0;
    for(TopExp_Explorer it(reopened,TopAbs_SOLID);it.More();it.Next()) {
        if(ordinal>=parts.size())return problem(error,"试验台几何出现重复实例。");
        GProp_GProps props;BRepGProp::VolumeProperties(it.Current(),props);
        const auto pt=props.CentreOfMass();const auto part=parts.at(ordinal++).toObject();
        if((XYZ{pt.X(),pt.Y(),pt.Z()}-xyz(part["centroidMm"])).length()>.1 ||
           std::abs(std::abs(props.Mass())/part["volumeMm3"].toDouble()-1)>.0005)
            return problem(error,"试验台 STEP 回读时实体顺序、体积或质心改变。");
    }
    if(ordinal!=parts.size())return problem(error,"试验台几何缺失，请检查各轮与轮架。");
    const auto digest=sha(out.filePath(cad));
    if(digest.isEmpty())return problem(error,"配套几何未能写出。");
    QJsonObject gx{{"stepFile",cad},{"parts",parts},{"bindings",bindings},{"version",1},
                   {"sha256",QString::fromLatin1(digest)},{"instanceOrder","step"},
                   {"initialViewDirection",QJsonArray{-.46,1.,-.3}}};
    XYZ top={pivot.x,pivot.y,input.piston.z};
    const double length=top.z-pivot.z;
    joints.append(joint(1,"配重垂向导向","Translational",2,1,top,{0,0,1}));
    joints.append(joint(2,"支柱伸缩","Translational",3,2,top,{0,0,1}));
    joints.append(joint(3,"转向架俯仰","Revolute",4,3,pivot,{0,1,0}));
    markers.append(marker(1,"支柱上安装点",2,top));markers.append(marker(2,"支柱下安装点",3,pivot));
    const QJsonObject plane{{"kind","Box"},{"center",p0.json()},{"size",size.json()}};
    for(int i=3;i<input.bodies.size();++i) {
        auto& b=input.bodies[i];int id=i+2;
        built.wheels<<b.name;built.radius_mm<<b.radius;
        joints.append(joint(joints.size()+1,b.name+" 轮轴","Revolute",id,4,b.center,b.axis));
        const QJsonObject wheel{{"kind","Sphere"},{"center",b.center.json()},{"radius",b.radius}};
        const QJsonObject pair{{"actionShape",wheel},{"baseShape",plane},{"tangentialStiffness",0.},
            {"normalDampingRate",18.},{"tangentialDampingRate",0.},{"collisionMargin",.01}};
        contacts.append(QJsonObject{{"id",contacts.size()+1},{"name",b.name+" 垂直接地"},{"contactType","CADContact"},
            {"actionBodyId",id},{"baseBodyId",1},{"stiffness",rig.stiffness_N_mm},{"frictionEnabled",false},
            {"staticFriction",.75},{"dynamicFriction",.6},{"analyticContact",pair}});
    }
    for(int id=2;id<=bodies.size();++id) {
        const auto name=bodies.at(id-1).toObject()["name"].toString();
        for(int i=0;i<2;++i)sensors.append(QJsonObject{{"id",sensors.size()+1},{"name",name+(i?" 垂向速度":" 垂向位置")},
            {"sensorType",i?"BodyVelocity":"BodyDisplacement"},{"targetBodyId",id},{"referenceBodyId",-1},
            {"coordSystem","GlobalFixed"},{"componentMode","Z"},{"variable",i?"Velocity":"Position"}});
    }
    const QJsonObject scenario{{"id",1},{"name","单架落震"},{"analysisType","Dynamic"},
        {"endTime",rig.duration_s},{"stepSize",rig.step_s},{"gravity",XYZ{0,0,-9806.65}.json()},
        {"usePreset",true},{"presetMode","CONTACT"}};
    Air::Plan law;law.study=Air::Study::Drop;law.p=rig.law;
    law.p.dropMass_kg=rig.upper_kg;law.p.sink_m_s=rig.sink_m_s;law.p.speed_m_s=0;law.p.mainCount=contacts.size();
    law.p.wheelMass_kg=rig.wheel_kg;law.p.tireK_N_m=rig.stiffness_N_mm*1000;law.p.autoCharge=0;
    const QJsonObject strut{{"id",1},{"name","落震油气支柱"},{"top",1},{"bottom",2},{"side_N",0.},
        {"length_mm",length},{"settings",law.encode()},{"characteristic",encodeOleo(rig.strut)}};
    const QJsonObject motion{{"bodies",bodies},{"joints",joints},{"markers",markers},{"contacts",contacts},
        {"sensors",sensors},{"scenarios",QJsonArray{scenario}}};
    Doc document;document.baseDirectory=out.path();
    document.root={{"formatVersion",1},{"geometryExchange",gx},{"motionData",motion},{"aircraftStruts",QJsonArray{strut}}};
    if(!writeNativeMotionDocument(out.filePath(file),document,error))return false;
    Doc restored;
    if(!readNativeMotionDocument(out.filePath(file),restored,error))return false;
    if(restored.bodyPartBindings.size()!=bodies.size() || restored.collection("contacts").size()!=contacts.size())
        return problem(error,"落震副本的几何绑定或接地记录不完整。");
    built.path=file;
    return true;
}
}  // namespace

bool buildRig(const Doc& src,const QString& cad,const Rig& r,const QString& folder,Built& answer,QString& error,
              const std::shared_ptr<std::atomic_bool>& cancel) {
    if(!verifyRig(src,r,error))return false;
    QFileInfo dest(folder);
    if(dest.exists() || dest.fileName().isEmpty() || !dest.dir().exists())return problem(error,"请选择新的副本文件夹，原文件将保留。");
    try {
        Collected input;
        if(!collect(src,cad,r,input,error,cancel))return false;
        Built next;
        QTemporaryDir temp(dest.dir().filePath(".landing-XXXXXX"));
        if(!temp.isValid())return problem(error,temp.errorString());
        if(cancel && cancel->load())return problem(error,"已取消。");
        if(!writeRig(r,input,temp.path(),next,error))return false;
        if(cancel && cancel->load())return problem(error,"已取消。");
        if(!dest.dir().rename(QFileInfo(temp.path()).fileName(),dest.fileName()))
            return problem(error,"无法写入副本，请检查输出路径或权限。");
        temp.setAutoRemove(false);
        next.path=QDir(folder).absoluteFilePath(next.path);
        answer=std::move(next);error.clear();return true;
    } catch(const Standard_Failure& ex) {
        return problem(error,"处理实体失败。"+QString::fromUtf8(ex.GetMessageString()));
    } catch(const std::exception& ex) {
        return problem(error,"生成落震副本失败。"+text(ex.what()));
    }
}
namespace {
// 同一行内的字和留白均属于确认操作，适配面板伸缩及高分屏。
class ConfirmationRow final:public QCheckBox {
  public:
    using QCheckBox::QCheckBox;
  protected:
    bool hitButton(const QPoint& pos) const override {return rect().contains(pos);}
};
class RigPanel final:public Dialog {
    struct Answer {Built built;QString issue;};
    struct Entry {QLineEdit* field;QString unit;double Rig::* member;double factor;};
    Model* owner;
    Doc source;
    QString cad,file;
    QVector<Connection> options;
    QComboBox* system;
    QTableWidget* check;
    QCheckBox* replace;
    QPushButton *start,*open,*quit;
    QWidget* controls;
    QLabel *info,*status;
    QVector<Entry> entries;
    Rig rig;
    std::shared_ptr<std::atomic_bool> stop;
    void selection() {
        const int k=system->currentIndex();
        if(k<0) {
            info->setText("未找到相连的垂直支柱和转向架。需要伸缩副、横向轮架铰和各轮的轮轴。");
            start->setEnabled(false);
            return;
        }
        rig.connection=options[k];
        const auto& c=options[k];check->setRowCount(0);
        const auto labels=MxMateJoints::objectLabels(source.collection("bodies"),"运动体");
        for(auto j:source.collection("joints")) {
            auto row=j.toObject();
            const int id=other(row,c.bogie),pin=row["id"].toInt(-1);
            if(id<0 || id==c.lower || id==c.upper || !enabled(row))continue;
            int i=check->rowCount();check->insertRow(i);
            auto* item=new QTableWidgetItem(labels.value(id));
            item->setCheckState(c.axles.contains(pin)?Qt::Checked:Qt::Unchecked);
            item->setData(Qt::UserRole,pin);
            check->setItem(i,0,item);check->setItem(i,1,new QTableWidgetItem(label(row)));
            auto kind=row["jointType"].toString();
            check->setItem(i,2,new QTableWidgetItem(kind=="Fixed"?"固定 → 自由轮轴":kind=="Revolute"?"自由轮轴":"需核对轴向"));
        }
        const auto gravity=xyz(source.collection("scenarios").at(0).toObject()["gravity"]);
        info->setText(QString("原机构有 %1 个驱动，%2 个机轮固定，重力 %3 m/s²。副本采用垂向导轨、独立轮轴和逐轮法向接触。")
            .arg(c.driveCount).arg(c.fixed).arg(gravity.length()/1000,0,'g',6));
        system->setToolTip(c.caption);
        replace->setChecked(false);open->setEnabled(false);status->clear();start->setEnabled(true);
    }
    bool live() const {
        if(activeMeasurementModel()!=owner)return false;
        const auto doc=measurementDocument();
        return source.root.value("geometryExchange")==doc.root.value("geometryExchange") &&
               source.root.value("motionData")==doc.root.value("motionData") &&
               source.root.value("assemblyOffsets")==doc.root.value("assemblyOffsets") &&
               source.root.value("assemblyPositions")==doc.root.value("assemblyPositions") &&
               source.root.value("aircraftSystem")==doc.root.value("aircraftSystem");
    }
    void build() {
        if(stop)return;
        if(!live()){status->setText("装配已改变，请重新打开。");return;}
        QString error;
        rig.connection.axles.clear();
        for(int i=0;i<check->rowCount();++i)if(check->item(i,0)->checkState()==Qt::Checked)
            rig.connection.axles<<check->item(i,0)->data(Qt::UserRole).toInt();
        for(auto& x:entries) {
            double v;
            if(!parsePhysicalValue(x.field->text(),x.unit,v,error)){status->setText(error);x.field->setFocus();return;}
            rig.*x.member=v*x.factor;
        }
        rig.replaceLoads=replace->isChecked();
        if(!verifyRig(source,rig,error)){status->setText(error);return;}
        const auto root=QFileDialog::getExistingDirectory(this,"选择试验台副本存放位置",{},QFileDialog::DontUseNativeDialog);
        if(root.isEmpty())return;
        QDir parent(root);QString name="三维落震台";
        for(int i=2;parent.exists(name);++i)name=QString("三维落震台 (%1)").arg(i);
        const auto where=parent.absoluteFilePath(name);
        auto task=std::make_shared<std::atomic_bool>(false);stop=task;
        controls->setEnabled(false);start->setEnabled(false);open->setEnabled(false);quit->setText("停止");
        status->setText("正在核对 STEP、轮心和几何绑定…");
        auto* worker=new QFutureWatcher<Answer>(this);
        connect(worker,&QFutureWatcher<Answer>::finished,this,[this,worker,task]{
            auto answer=worker->result();worker->deleteLater();
            if(stop!=task)return;
            controls->setEnabled(true);start->setEnabled(true);quit->setText("关闭");stop.reset();
            if(!answer.issue.isEmpty()){status->setText(answer.issue);return;}
            file=answer.built.path;
            if(!live()){status->setText("已切换模型，副本另存于 "+file);return;}
            open->setEnabled(true);
            status->setText(QString("已写入 %1 个机轮和 %2 个实体。%3").arg(answer.built.wheels.size()).arg(answer.built.solids).arg(file));
            for(int j=0,k=0;j<check->rowCount();++j)if(check->item(j,0)->checkState()==Qt::Checked)
                check->setItem(j,3,new QTableWidgetItem(QString::number(answer.built.radius_mm[k++],'f',3)));
        });
        auto input=source;auto setting=rig;auto step=cad;
        worker->setFuture(QtConcurrent::run([input,setting,step,where,task]{
            Answer result;
            if(!buildRig(input,step,setting,where,result.built,result.issue,task) && result.issue.isEmpty())
                result.issue="未能生成试验台副本。";
            return result;
        }));
    }
    void closeEvent(QCloseEvent* e) override {if(stop)*stop=true;Dialog::closeEvent(e);}
  public:
    explicit RigPanel(Context& ctx):Dialog(ctx.parent->window()),owner(ctx.model),source(ctx.doc),cad(ctx.stepFile()) {
        setObjectName("mxFleetRig");setWindowTitle("三维落震台");setModal(false);setAttribute(Qt::WA_DeleteOnClose);
        auto* panel=new QWidget;auto* root=new QVBoxLayout(panel);
        controls=new QWidget;root->addWidget(controls,1);
        auto* body=new QVBoxLayout(controls);body->setContentsMargins(0,0,0,0);
        system=new QComboBox;system->setObjectName("mxFleetChain");
        system->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        options=candidates(source);
        for(auto& c:options)system->addItem(c.caption);
        auto* select=new QFormLayout;select->addRow("外筒 → 内筒 → 轮架",system);body->addLayout(select);
        check=new QTableWidget;check->setObjectName("mxFleetAxles");check->verticalHeader()->hide();
        check->setColumnCount(4);check->setHorizontalHeaderLabels({"机轮","原轮轴","副本处理","实测半径 (mm)"});
        check->setEditTriggers(QAbstractItemView::NoEditTriggers);check->setAlternatingRowColors(true);
        check->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        body->addWidget(check,1);
        info=new QLabel;info->setWordWrap(true);body->addWidget(info);
        QString sourceName="双气室示例";
        rig.strut=sys::example(sys::Test::Drop).strut;
        Fleet::Setup setup;QString issue;
        const auto saved=source.root.value("aircraftSystem");
        if(saved.isObject() && Setup::read(saved.toObject(),setup,issue) &&
           setup.plane.test!=sys::Test::Raise && setup.plane.test!=sys::Test::Lower) {
            rig.law=setup.plane.common;rig.strut=setup.plane.strut;
            sourceName=text(setup.plane.name);
            if(setup.plane.test==sys::Test::Drop) {
                rig.upper_kg=rig.law.dropMass_kg;rig.sink_m_s=rig.law.sink_m_s;
                rig.gap_mm=setup.plane.settings.gap_m*1000;
            }
            rig.stiffness_N_mm=rig.law.tireK_N_m/1000;
        }
        auto* group=new QGroupBox("试验边界");body->addWidget(group);
        auto* form=new QGridLayout(group);
        auto add=[&](const char* title,const char* key,const char* unit,double Rig::* field,double k=1.) {
            auto* edit=new QLineEdit(QString::number((rig.*field)/k,'g',13));edit->setObjectName(key);
            edit->setMinimumWidth(0);edit->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            int i=entries.size()/3,j=(entries.size()%3)*2;
            form->addWidget(new QLabel(title),i,j);form->addWidget(edit,i,j+1);entries.push_back({edit,unit,field,k});
        };
        add("外筒与配重 (kg)","mxRigUpper","kg",&Rig::upper_kg);
        add("内筒 (kg)","mxRigLower","kg",&Rig::lower_kg);
        add("转向架 (kg)","mxRigBogie","kg",&Rig::bogie_kg);
        add("单轮质量 (kg)","mxRigWheel","kg",&Rig::wheel_kg);
        add("下沉速度 (m/s)","mxRigSink","m/s",&Rig::sink_m_s);
        add("净空 (mm)","mxRigGap","mm",&Rig::gap_mm);
        add("径向刚度 (N/mm)","mxRigK","N/mm",&Rig::stiffness_N_mm);
        add("步长 (ms)","mxRigStep","ms",&Rig::step_s,.001);
        add("时长 (s)","mxRigDuration","s",&Rig::duration_s);
        auto* description=new QLabel(QString("支柱取自 %1　%2　额定行程 %3 mm").arg(sourceName,gasTitle(rig.strut.gas)).arg(rig.law.maxStroke_m*1000));
        description->setWordWrap(true);body->addWidget(description);
        replace=new ConfirmationRow("在副本中替换原驱动、约束及质量，按几何估算惯量，重力向下 9.80665 m/s²");
        replace->setObjectName("mxRigConfirm");body->addWidget(replace);
        status=new QLabel;status->setObjectName("mxRigStatus");status->setWordWrap(true);
        status->setTextInteractionFlags(Qt::TextSelectableByMouse);root->addWidget(status);
        auto* buttons=new QHBoxLayout;buttons->addStretch(1);root->addLayout(buttons);
        start=new QPushButton("生成副本");start->setObjectName("mxRigBuild");buttons->addWidget(start);
        open=new QPushButton("打开副本");open->setObjectName("mxRigOpen");open->setEnabled(false);buttons->addWidget(open);
        quit=new QPushButton("关闭");quit->setObjectName("mxRigClose");buttons->addWidget(quit);
        connect(system,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{selection();});
        auto edited=[this] {
            if(stop)return;
            status->clear();
            if(file.isEmpty())return;
            file.clear();open->setEnabled(false);
            QSignalBlocker blocker(check);
            for(int j=0;j<check->rowCount();++j)delete check->takeItem(j,3);
        };
        for(auto& e:entries)connect(e.field,&QLineEdit::textEdited,this,edited);
        connect(check,&QTableWidget::itemChanged,this,[edited](QTableWidgetItem* item){if(item && !item->column())edited();});
        connect(replace,&QCheckBox::toggled,this,edited);
        connect(start,&QPushButton::clicked,this,[this]{build();});
        connect(quit,&QPushButton::clicked,this,[this]{if(stop){*stop=true;status->setText("正在停止…");}else close();});
        connect(open,&QPushButton::clicked,this,[this]{
            if(!live()){status->setText("当前模型已更改，副本仍可单独打开。");return;}
            const auto path=file;
            close();
            auto* hub=MotionPanelHub::instance();
            hub->uneditAll(true);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            auto* tree=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
            if(tree)tree->addModelBrowserTree();
            hub->importMotionJsonInteractive(path);
        });
        selection();
        if(!issue.isEmpty()){status->setText(issue);start->setEnabled(false);}
        setContentWidget(panel);
        const int h=MxFunctions::UiMetrics::controlHeight();
        const auto* parent=ctx.parent->window();QRect bounds(parent->mapToGlobal({}),parent->size());
        resize(std::min(bounds.width()-h,36*h),std::min(bounds.height()-h,24*h));
        move(bounds.center()-QPoint(width()/2,height()/2));
    }
    ~RigPanel() override {if(stop)*stop=true;}
};
}  // namespace
void showRig(Context& ctx) {
    static QPointer<RigPanel> open;
    if(open)open->close();
    open=new RigPanel(ctx);open->show();
}
}  // namespace MxMotionExt::Trial::Fleet

namespace MxMotionExt::Trial {
void openAircraftRig(Context& ctx){Fleet::showRig(ctx);}
}  // namespace MxMotionExt::Trial
