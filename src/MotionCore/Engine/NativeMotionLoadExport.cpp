#include "NativeMotionLoadExport.h"
#include "NativeMotionSolver.h"
#include "motion/core/Matrix.h"

#include <Eigen/Geometry>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QRegularExpression>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>
#include <QLocale>
#include <numeric>
#include <set>
#include <stdexcept>

namespace MotionOcc {
namespace {
using Vec=Eigen::Vector3d;
[[noreturn]] void fail(const QString& message){throw std::runtime_error(message.toStdString());}
Vec vector(const Vector3d& value){return {value[0],value[1],value[2]};}
Vector3d array(const Vec& value){return {value.x(),value.y(),value.z()};}
QJsonArray json(const Vector3d& value){return {value[0],value[1],value[2]};}
double magnitude(const Vector3d& value){return std::hypot(value[0],value[1],value[2]);}
QString number(double value){return QString::number(value,'g',16);}
QString csv(QString value){value.replace('"',QStringLiteral("\"\""));return '"'+value+'"';}

void validateResult(const NativeMotionInput& input,const RigidResult& result)
{
    if(result.scenarioId!=input.scenario.id||result.frames.empty())fail(QStringLiteral("当前方案没有可导出的求解结果。"));
    double previous=-std::numeric_limits<double>::infinity();
    for(const auto& frame:result.frames){
        if(!std::isfinite(frame.seconds)||frame.seconds<0||frame.seconds<=previous)fail(QStringLiteral("载荷结果时间轴无效。"));
        previous=frame.seconds;
    }
}

const ResultChannel& channel(const RigidResult& result,const NativeLoadSource& source,
                             const QString& variable,const QString& unit)
{
    const ResultChannel* found=nullptr;
    for(const auto& entry:result.channels)if(entry.sourceType==source.collection&&entry.sourceId==source.id&&entry.variable==variable){
        if(found)fail(QStringLiteral("载荷结果通道重复。"));found=&entry;
    }
    if(!found||found->components!=3||found->values.size()!=3*result.frames.size()||found->unit!=unit)
        fail(QStringLiteral("%1 %2 缺少完整的 %3 通道或单位不匹配。")
            .arg(source.collection).arg(source.id).arg(variable));
    for(double value:found->values)if(!std::isfinite(value))fail(QStringLiteral("载荷结果包含非有限值。"));
    return *found;
}
Vec sample(const ResultChannel& source,std::size_t frame)
{
    return {source.values[3*frame],source.values[3*frame+1],source.values[3*frame+2]};
}
const std::vector<std::pair<QString,QString>>& sourceTypes()
{
    static const std::vector<std::pair<QString,QString>> types={
        {"joints","运动副"},{"drives","驱动"},{"couplings","耦合副"},
        {"springs","弹簧阻尼"},{"scalarForces","两点力"},{"scalarTorques","两点力矩"},
        {"threePointForces","三点力"},{"threePointTorques","三点力矩"},{"vectorForces","矢量载荷"},
        {"softStops","限位"},{"tensionCables","只拉绳索"},{"pulleyCables","滑轮绳索"},
        {"flexibleCables","柔性线缆"},{"contacts","接触"}};
    return types;
}

QString sourceType(const QString& key)
{
    for (const auto& t:sourceTypes()) if (t.first==key) return t.second;
    return {};
}

QString sourceName(const NativeLoadSource& s,const QJsonObject& row)
{
    QString name=row["name"].toString().trimmed();
    if (name.isEmpty()) name=sourceType(s.collection)+QString::number(s.id);
    if (s.station>0) name += (s.collection=="pulleyCables"?QStringLiteral(" / 滑轮 %1"):QStringLiteral(" / 夹具 %1")).arg(s.station);
    return name;
}

bool jointSource(const QString& c) { return c=="joints" || c=="couplings" || c=="drives"; }
// 施力模式没有沿自由轴的运动约束，应读取限幅后施加在基本端的实际载荷。
bool effortSource(const NativeLoadSource& source,const QJsonObject& def) {
    const auto mode=def.value("controlMode").toString();
    return source.collection=="drives" && (mode=="Force" || mode=="Torque");
}

QString unsupported(const NativeLoadSource& s,const QJsonObject& row)
{
    const auto& c=s.collection;
    if (s.id<0 || s.station<0 || sourceType(c).isEmpty() || row.isEmpty())
        return QStringLiteral("未找到所选载荷源。");
    if (c=="contacts")
        return QStringLiteral("接触结果仅记录区间峰值，缺少同步作用点。请从结果曲线导出接触力。");
    if (c=="couplings" && row["couplingType"]=="Cable")
        return QStringLiteral("绳索耦合包含四个作用端，请分别选择导向副的反力。");
    if (s.station) {
        const bool wheel=c=="pulleyCables";
        const auto rows=row[wheel?"pulleys":"waypoints"].toArray();
        if ((!wheel && c!="flexibleCables") || s.station>rows.size() || !rows.at(s.station-1).isObject())
            return QStringLiteral("所选滑轮或线缆夹具不存在。");
        if (!wheel) {
            const auto mode=rows.at(s.station-1).toObject()["clampMode"].toString();
            if (row["routeMode"]!="Waypoints" || (mode!="Clamped" && mode!="Pinned"))
                return QStringLiteral("此路径点未安装夹具。");
        }
    }
    return {};
}

bool validSide(const NativeLoadSource& s,const QJsonObject& row,NativeLoadEnd end)
{
    const bool first=end==NativeLoadEnd::I;
    if (!first && end!=NativeLoadEnd::J) return false;
    if (s.station || s.collection=="vectorForces") return first;
    if (s.collection=="threePointForces" || s.collection=="threePointTorques" ||
       ((s.collection=="scalarForces" || s.collection=="scalarTorques") && row["actionOnly"].toBool()))
        return !first;
    if (s.collection=="flexibleCables" && row[first?"endConditionI":"endConditionJ"].toString()=="Free")
        return false;
    return true;
}

QJsonObject definition(const NativeMotionInput& input,const NativeLoadSource& source)
{
    const auto value=input.document.entity(source.collection,source.id);
    const auto issue=unsupported(source,value);
    if (!issue.isEmpty()) fail(issue);
    return value;
}

QString bodyLabel(const NativeMotionInput& input,const NativeLoadSource& s,const QJsonObject& row,NativeLoadEnd end)
{
    if (!validSide(s,row,end)) return {};
    const auto& doc=input.document;
    const bool first=end==NativeLoadEnd::I;
    const auto& c=s.collection;
    const auto side=first?QStringLiteral("I"):QStringLiteral("J");
    const auto jointBody=[&](int id,bool i){
        return doc.entity("joints",id).value(i?"actionBodyId":"baseBodyId").toInt(-1);
    };
    int id=row["body"+side+"Id"].toInt(-1);
    if (s.station) {
        const auto a=row[c=="pulleyCables"?"pulleys":"waypoints"].toArray();
        id=a.at(s.station-1).toObject().value("bodyId").toInt(-1);
    } else if (c=="joints") id=jointBody(s.id,first);
    else if (c=="drives") id=jointBody(row["targetJointId"].toInt(-1),first);
    else if (c=="couplings") id=jointBody(row[first?"firstJointId":"secondJointId"].toInt(-1),true);
    else if (c=="springs" && row["jointId"].toInt(-1)>=0) id=jointBody(row["jointId"].toInt(),first);
    else if (c=="vectorForces") id=row["bodyId"].toInt(-1);
    else if (c=="threePointForces" || c=="threePointTorques") id=row["bodyIId"].toInt(-1);
    else if (c!="flexibleCables" && c!="pulleyCables" && row["marker"+side+"Id"].toInt(-1)>=0)
        id=doc.entity("markers",row["marker"+side+"Id"].toInt()).value("bodyId").toInt(-1);
    const auto body=id<0?QStringLiteral("大地"):
        doc.entity("bodies",id).value("name").toString(QStringLiteral("运动体 %1").arg(id));
    if (s.station) return body;
    return side+QStringLiteral(" · ")+body;
}

struct FieldKeys {
    QString point,force,torque;
};

FieldKeys fields(const NativeLoadSource& source,const QJsonObject& row,NativeLoadEnd end)
{
    const auto label=end==NativeLoadEnd::I?QStringLiteral("I"):QStringLiteral("J");
    const auto suffix="_"+QString::number(source.station);
    if (source.collection=="pulleyCables") {
        if (source.station) return {"PulleyCenter"+suffix,"PulleyReaction"+suffix,"PulleyMoment"+suffix};
        return {"AnchorPoint"+label,"AnchorForce"+label,{}};
    }
    if (source.collection=="flexibleCables") {
        const QString id=source.station?suffix:label;
        return {"ClampPoint"+id,"ClampForce"+id,"ClampTorque"+id};
    }
    // 气动力的 MomentCM 是关于质心的矩。PointI 的独立力偶为零，不能重复计入力臂。
    if (source.collection=="vectorForces" && row["loadType"]=="Aerodynamic") return {"PointI","ForceI",{}};
    return {"Point"+label,"Force"+label,"Torque"+label};
}

std::vector<NativeLoadSample> directLoads(const RigidResult& result,const NativeLoadSource& source,
                                              const QJsonObject& row,NativeLoadEnd end)
{
    const auto k=fields(source,row,end);
    const auto& p=channel(result,source,k.point,"mm");
    const auto& f=channel(result,source,k.force,"N");
    const auto* m=k.torque.isEmpty()?nullptr:&channel(result,source,k.torque,QStringLiteral("N·mm"));
    std::vector<NativeLoadSample> output;
    output.reserve(result.frames.size());
    for (std::size_t i=0;i<result.frames.size();++i)
        output.push_back({result.frames[i].seconds,array(sample(p,i)),array(sample(f,i)),m?array(sample(*m,i)):Vector3d{}});
    return output;
}

Eigen::Quaterniond quaternion(const Quaterniond& value)
{
    Eigen::Quaterniond q(value[0],value[1],value[2],value[3]);
    if(!q.coeffs().allFinite()||q.squaredNorm()<1e-24)fail(QStringLiteral("载荷坐标转换的运动体四元数无效。"));
    return q.normalized();
}
const BodyState& bodyState(const RigidFrame& frame,int id)
{
    const BodyState* found=nullptr;
    for(const auto& body:frame.bodies)if(body.bodyId==id){
        if(found)fail(QStringLiteral("载荷坐标转换遇到重复运动体结果。"));found=&body;
    }
    if(!found||!vector(found->positionMm).allFinite())fail(QStringLiteral("载荷坐标转换缺少完整运动体位姿。"));
    return *found;
}

Vec targetBodyOffset(const NativeMotionInput& input,const RigidResult& result,
                     const NativeLoadExportOptions& options)
{
    if(options.targetBodyId<0)return vector(options.targetPointMm);
    if(input.document.entity("bodies",options.targetBodyId).isEmpty())
        fail(QStringLiteral("目标节点绑定的运动体不存在。"));
    for(const auto& flex:result.flexBodies)if(flex.bodyId==options.targetBodyId)
        fail(QStringLiteral("目标节点属于柔性体，尚未建立该节点到真实逐帧变形网格的对应关系；不能用接口刚体位姿代替其节点位置。"));
    const PreparedBody* prepared=nullptr;
    for(const auto& body:input.bodies)if(body.body.id==options.targetBodyId) {
        if(prepared)fail(QStringLiteral("目标节点的运动体定义重复。"));
        prepared=&body;
    }
    if(!prepared || !vector(prepared->properties.centerMm).allFinite())
        fail(QStringLiteral("目标节点缺少求解时的初始质心数据。"));
    return vector(options.targetPointMm)-vector(prepared->properties.centerMm);
}

void writeAtomic(const QString& path,const QByteArray& data)
{
    if(path.isEmpty())fail(QStringLiteral("导出路径为空。"));
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)||file.write(data)!=data.size()||!file.commit())
        fail(QStringLiteral("无法完整保存载荷文件：%1").arg(file.errorString()));
}

std::vector<NativeLoadSample> series(const NativeMotionInput& input,const RigidResult& result,
                                    const NativeLoadSource& source,NativeLoadEnd end,
                                    double* momentScale=nullptr)
{
    validateResult(input,result);const auto sourceDefinition=definition(input,source);
    if (!validSide(source,sourceDefinition,end))
        fail(QStringLiteral("%1 所选端没有受载体或夹具。").arg(sourceName(source,sourceDefinition)));
    if (!jointSource(source.collection)) return directLoads(result,source,sourceDefinition,end);
    const bool effort=effortSource(source,sourceDefinition);
    const auto& force=channel(result,source,effort?"ActuationForce":"ReactionForce",QStringLiteral("N"));
    const auto& torque=channel(result,source,effort?"ActuationTorque":"ReactionTorque",QStringLiteral("N·mm"));
    // 驱动自身的位置为 J 端位置，需用关联副的实际 I、J 端点。
    NativeLoadSource markerSource=source;
    if(source.collection=="drives")markerSource={"joints",sourceDefinition.value("targetJointId").toInt(-1)};
    const auto& pointI=channel(result,markerSource,"Position",QStringLiteral("mm"));
    const auto& pointJ=channel(result,markerSource,"PositionJ",QStringLiteral("mm"));
    std::vector<NativeLoadSample> output;output.reserve(result.frames.size());
    for(std::size_t frame=0;frame<result.frames.size();++frame){
        const Vec pI=sample(pointI,frame),pJ=sample(pointJ,frame);
        const Vec fJ=sample(force,frame);
        // 力控马达的两侧力同作用于 I 点，保存的力矩为纯力偶。先合成关于 J 点的力矩。
        const Vec mJ=effort?sample(torque,frame)+(pI-pJ).cross(fJ):sample(torque,frame);
        // MotionEngine's Get_react_* is the wrench on body J, about marker J.
        // A fixed 1 kg body in 9.81 m/s² gravity gives raw FJz=-9.81 N;
        // equilibrium requires FIz=+9.81 N. Keep this conversion at export.
        Vec p=pJ,f=fJ,m=mJ;
        if (end==NativeLoadEnd::I) {
            p=pI; f=-fJ;
            const Vec lever=(pJ-pI).cross(f);
            m=-mJ+lever;
            // 两项抵消时，应按参与运算的同量纲数值评估舍入误差。原始输出不截断。
            if (momentScale) *momentScale=std::max({*momentScale,magnitude(array(mJ)),magnitude(array(lever))});
        }
        output.push_back({result.frames[frame].seconds,array(p),array(f),array(m)});
    }
    return output;
}

struct PreparedLoads {
    struct Row {
        NativeLoadRequest request;
        QString name,side;
        std::vector<NativeLoadSample> values;
        double momentScale=0.;
    };
    std::vector<Row> sources;
    std::vector<std::size_t> frames;
    NativeLoadPeak peak=NativeLoadPeak::Auto;
};

std::vector<std::size_t> selectedFrames(const std::vector<NativeLoadSample>& values,
                                        const NativeLoadExportOptions& options,NativeLoadPeak& peak,double momentScale)
{
    if (options.frames==NativeLoadFrames::Specified) {
        if (options.frameIndex>=values.size()) fail(QStringLiteral("指定帧超出已求解范围。"));
        return {options.frameIndex};
    }
    if (options.frames==NativeLoadFrames::All) {
        std::vector<std::size_t> frames(values.size());
        std::iota(frames.begin(),frames.end(),0);
        return frames;
    }
    if (options.frames!=NativeLoadFrames::Maximum) fail(QStringLiteral("请选择提取时刻。"));
    peak=options.peak;
    const auto& c=options.components;
    const bool force=c[0]||c[1]||c[2], moment=c[3]||c[4]||c[5];
    if (peak==NativeLoadPeak::Auto) {
        // 优先合力。对只有力矩的载荷，默认用合力矩选峰。
        const bool hasForce=force && std::any_of(values.begin(),values.end(),[](const auto& v){
            return magnitude(v.forceN)>0.;
        });
        peak=hasForce || !moment?NativeLoadPeak::Force:NativeLoadPeak::Moment;
    }
    if (peak==NativeLoadPeak::Force && !force) fail(QStringLiteral("按合力选峰，请勾选力分量。"));
    if (peak==NativeLoadPeak::Moment && !moment) fail(QStringLiteral("按合力矩选峰，请勾选力矩分量。"));
    if (peak!=NativeLoadPeak::Force && peak!=NativeLoadPeak::Moment) fail(QStringLiteral("请选择峰值类型。"));
    const auto score=[&](const NativeLoadSample& v){
        const double norm=magnitude(peak==NativeLoadPeak::Force?v.forceN:v.torqueNmm);
        if (!std::isfinite(norm)) fail(QStringLiteral("载荷幅值超出有效范围。"));
        return norm;
    };
    double maximum=0.;
    for (const auto& v:values) maximum=std::max(maximum,score(v));
    const double scale=peak==NativeLoadPeak::Moment?std::max(maximum,momentScale):maximum;
    const double tolerance=64.*std::numeric_limits<double>::epsilon()*scale;
    for (std::size_t i=0;i<values.size();++i) if (maximum-score(values[i])<=tolerance) return {i};
    fail(QStringLiteral("无法确定峰值帧。"));
}

PreparedLoads prepareLoads(const NativeMotionInput& input,const RigidResult& result,
                           const std::vector<NativeLoadRequest>& requests,const NativeLoadExportOptions& options)
{
    validateResult(input,result);
    if (requests.empty()) fail(QStringLiteral("请选择载荷源。"));
    if (options.frames==NativeLoadFrames::Maximum && options.peakSource>=requests.size())
        fail(QStringLiteral("请选择有效的峰值参考源。"));
    if (!std::isfinite(options.scale)) fail(QStringLiteral("请输入有效的缩放系数。"));
    if (std::none_of(options.components.begin(),options.components.end(),[](bool b){return b;}))
        fail(QStringLiteral("请选择力或力矩分量。"));
    if (options.useTargetPoint && !vector(options.targetPointMm).allFinite())
        fail(QStringLiteral("目标点坐标无效。"));
    if (options.targetBodyId < -1 || (options.targetBodyId>=0 && !options.useTargetPoint))
        fail(QStringLiteral("随动目标需要初始坐标和运动体。"));
    std::vector<Vec> targets;
    if (options.useTargetPoint) {
        const Vec offset=targetBodyOffset(input,result,options);
        targets.reserve(result.frames.size());
        for (const auto& frame:result.frames) {
            Vec target=offset;
            if (options.targetBodyId>=0) {
                const auto& body=bodyState(frame,options.targetBodyId);
                target=vector(body.positionMm)+quaternion(body.rotation)*offset;
            }
            if (!target.allFinite()) fail(QStringLiteral("随动目标点坐标无效。"));
            targets.push_back(target);
        }
    }
    PreparedLoads batch;
    std::set<int> nodes;
    std::set<std::tuple<QString,int,int,NativeLoadEnd>> unique;
    for (const auto& item:requests) {
        const auto& source=item.source;
        const auto def=definition(input,source);
        const auto name=sourceName(source,def);
        if (!unique.emplace(source.collection,source.id,source.station,item.end).second)
            fail(QStringLiteral("%1 的同一端重复选取。").arg(name));
        if (options.format!=NativeLoadFormat::Csv) {
            const bool bulk=options.format==NativeLoadFormat::NastranBdf || options.format==NativeLoadFormat::BulkInclude;
            if (item.nodeId<=0 || (bulk && item.nodeId>99999999) ||
                (options.format==NativeLoadFormat::AbaqusInp && item.nodeId>999999999))
                fail(QStringLiteral("请为 %1 指定有效的有限元节点编号。").arg(name));
            if (!nodes.insert(item.nodeId).second)
                fail(QStringLiteral("节点 %1 重复。请为每个载荷源指定不同的节点。").arg(item.nodeId));
        } else if (item.nodeId<0) fail(QStringLiteral("节点编号不能为负数。"));
        const auto side=source.station?QString::number(source.station):
            (item.end==NativeLoadEnd::I?QStringLiteral("I"):QStringLiteral("J"));
        double momentScale=0.;
        auto values=series(input,result,source,item.end,&momentScale);
        for (std::size_t i=0;i<values.size();++i) {
            auto& v=values[i];
            // 先用完整的全局力换点，再按所选分量和比例输出。只勾选力矩也要保留力臂效应。
            if (options.useTargetPoint) {
                const Vec lever=(vector(v.pointMm)-targets[i]).cross(vector(v.forceN));
                momentScale=std::max({momentScale,magnitude(v.torqueNmm),magnitude(array(lever))});
                v.torqueNmm=array(vector(v.torqueNmm)+lever);
                v.pointMm=array(targets[i]);
            }
            for (int j=0;j<3;++j) {
                v.forceN[j]=options.components[j]?options.scale*v.forceN[j]:0.;
                v.torqueNmm[j]=options.components[j+3]?options.scale*v.torqueNmm[j]:0.;
            }
            if (!vector(v.forceN).allFinite() || !vector(v.torqueNmm).allFinite())
                fail(QStringLiteral("%1 换点或缩放后超出有效范围。").arg(name));
        }
        momentScale*=std::abs(options.scale);
        if (!std::isfinite(momentScale)) fail(QStringLiteral("换点前的力矩量级超出有效范围。"));
        batch.sources.push_back({item,name,side,std::move(values),momentScale});
    }
    const auto ref=options.frames==NativeLoadFrames::Maximum?options.peakSource:0;
    batch.frames=selectedFrames(batch.sources[ref].values,options,batch.peak,batch.sources[ref].momentScale);
    return batch;
}

QStringList componentLabels(const NativeLoadExportOptions& o)
{
    static const QStringList labels{"Fx_N","Fy_N","Fz_N","Mx_Nmm","My_Nmm","Mz_Nmm"};
    QStringList selected;
    for (int d=0;d<6;++d) if (o.components[d]) selected<<labels[d];
    return selected;
}

double component(const NativeLoadSample& v,int dof)
{
    return dof<3?v.forceN[dof]:v.torqueNmm[dof-3];
}

QString oneLine(QString s)
{
    return s.replace('\n',' ').replace('\r',' ').replace('\t',' ');
}

void writeCsv(QTextStream& out,const PreparedLoads& b,const NativeLoadExportOptions& o)
{
    out<<"LoadCase,SourceType,SourceName,FrameIndex,Time_s,NodeID,End,PointX_mm,PointY_mm,PointZ_mm,"
       <<componentLabels(o).join(',')<<'\n';
    for (auto i:b.frames) for (const auto& row:b.sources) {
        const auto& v=row.values[i];
        out<<csv(o.name)<<','<<csv(row.request.source.collection)<<','<<csv(row.name)<<','<<i<<','
           <<number(v.seconds)<<','<<row.request.nodeId<<','<<row.side;
        for (double x:v.pointMm) out<<','<<number(x);
        for (int d=0;d<6;++d) if (o.components[d]) out<<','<<number(component(v,d));
        out<<'\n';
    }
}

QString realField(double x)
{
    // 逗号自由格式同样区分整型与实型。保留小数点或指数，控制单卡行宽。
    QString value=QString::number(x,'G',11);
    if (!value.contains('.') && !value.contains('E')) value.append('.');
    return value;
}

void writeBulk(QTextStream& out,const PreparedLoads& b,const NativeLoadExportOptions& o)
{
    out<<"$ MxSim.Motion static loads\n$ LoadCase: "<<oneLine(o.name)
       <<"\n$ N, mm, N*mm, s. CID=0. Reference: ";
    if (o.targetBodyId>=0) out<<"picked node transformed with body pose each frame\n$ Target body ID: "<<o.targetBodyId;
    else out<<(o.useTargetPoint?"explicit fixed global target point":"selected marker; target grid must be located there");
    out<<"\n$ Use LOAD=SID for each static snapshot. Mesh, materials and supports are external.\n";
    const bool deck=o.format==NativeLoadFormat::NastranBdf;
    if (deck) {
        out<<"CEND\n";
        for (auto i:b.frames) out<<"SUBCASE "<<i+1<<"\n  LOAD = "<<i+1<<'\n';
        out<<"BEGIN BULK\n";
    }
    for (auto i:b.frames) {
        const auto sid=i+1;
        if (sid>99999999) fail(QStringLiteral("载荷集编号超过 8 位。"));
        out<<"$ Frame "<<i<<" Time "<<number(b.sources.front().values[i].seconds)<<" s SID "<<sid<<'\n';
        bool any=false;
        for (const auto& row:b.sources) {
            const auto& v=row.values[i];
            out<<"$ Node "<<row.request.nodeId<<" End "<<row.side<<" Point_mm "
               <<number(v.pointMm[0])<<' '<<number(v.pointMm[1])<<' '<<number(v.pointMm[2])<<'\n';
            const auto add=[&](const char* keyword,const Vector3d& x) {
                if (x[0]==0. && x[1]==0. && x[2]==0.) return;
                out<<keyword<<','<<sid<<','<<row.request.nodeId<<",0,1.0,"
                   <<realField(x[0])<<','<<realField(x[1])<<','<<realField(x[2])<<'\n';
                any=true;
            };
            add("FORCE",v.forceN);
            add("MOMENT",v.torqueNmm);
        }
        // 空载帧也保留可引用的 SID。零倍率保证载荷为零，方向向量满足非零要求。
        if (!any) {
            const auto it=std::find(o.components.begin(),o.components.end(),true);
            const auto dof=std::distance(o.components.begin(),it);
            out<<"$ Zero load at this frame (scale = 0)\n"
               <<(dof<3?"FORCE":"MOMENT")<<','<<sid<<','<<b.sources.front().request.nodeId<<",0,0.0";
            for (int d=0;d<3;++d) out<<(d==dof%3?",1.":",0.");
            out<<'\n';
        }
    }
    if (deck) out<<"ENDDATA\n";
}

void writeInp(QTextStream& out,const PreparedLoads& b,const NativeLoadExportOptions& o)
{
    out<<"** MxSim.Motion static load steps\n** LoadCase: "<<oneLine(o.name)
       <<"\n** Units: N, mm, N*mm, s. OP=NEW replaces prior concentrated loads.\n"
       <<"*HEADING\nMxSim.Motion Load Export - "<<oneLine(o.name).left(160)<<'\n';
    std::size_t step=0;
    for (auto i:b.frames) {
        out<<"** Frame "<<i<<" Time "<<number(b.sources.front().values[i].seconds)<<" s\n"
           <<"*STEP, NAME=LOAD_STEP_"<<++step<<"\n*STATIC\n*CLOAD, OP=NEW\n";
        for (const auto& row:b.sources) {
            const auto& v=row.values[i];
            out<<"** Node "<<row.request.nodeId<<" End "<<row.side<<" Point_mm ("
               <<number(v.pointMm[0])<<", "<<number(v.pointMm[1])<<", "<<number(v.pointMm[2])<<")\n";
            for (int d=0;d<6;++d)
                if (o.components[d]) out<<row.request.nodeId<<", "<<d+1<<", "<<number(component(v,d))<<'\n';
        }
        out<<"*END STEP\n";
    }
}

void writeCommands(QTextStream& out,const PreparedLoads& b,const NativeLoadExportOptions& o)
{
    out<<"! MxSim.Motion static load steps\n! LoadCase: "<<oneLine(o.name)
       <<"\n! Units: N, mm, N*mm, s. Node axes must be global. TIME is the static step number.\n"
       <<"/SOLU\nANTYPE,0\nFCUM,REPL\n";
    const char* labels[6]={"FX","FY","FZ","MX","MY","MZ"};
    std::size_t step=0;
    for (auto i:b.frames) {
        out<<"! Frame "<<i<<" SimTime "<<number(b.sources.front().values[i].seconds)<<" s\n"
           <<"TIME,"<<++step<<"\n";
        for (const auto& row:b.sources) {
            const auto& v=row.values[i];
            out<<"! Node "<<row.request.nodeId<<" End "<<row.side<<" Point_mm ("
               <<number(v.pointMm[0])<<", "<<number(v.pointMm[1])<<", "<<number(v.pointMm[2])<<")\n";
            for (int d=0;d<6;++d)
                if (o.components[d]) out<<"F,"<<row.request.nodeId<<','<<labels[d]<<','<<number(component(v,d))<<'\n';
        }
        out<<"LSWRITE,"<<step<<'\n';
    }
    out<<"FINISH\n";
}

void writeMx(QTextStream& out,const PreparedLoads& b,const NativeLoadExportOptions& o)
{
    const bool hasForce=o.components[0] || o.components[1] || o.components[2];
    const bool hasMoment=o.components[3] || o.components[4] || o.components[5];
    out<<"*implicit_analysis\r\n";
    std::size_t step=0;
    for (auto i:b.frames) {
        ++step;
        out<<"*subcase, name = \"MB_"<<step<<"_t"<<number(b.sources.front().values[i].seconds)<<"s\"\r\n"
           <<"*analysis, type = linearstatic, inrel = -2\r\n*load\r\n";
        if (hasForce) out<<"\"MB_Force_"<<step<<"\", 1\r\n";
        if (hasMoment) out<<"\"MB_Moment_"<<step<<"\", 1\r\n";
        out<<"\r\n";
    }
    step=0;
    for (auto i:b.frames) {
        ++step;
        const auto writeGroup=[&](int first) {
            out<<(first==0?"*nodalload, type = force, name = \"MB_Force_":"*nodalload, type = moment, name = \"MB_Moment_")
               <<step<<"\"\r\n";
            for (const auto& row:b.sources)
                for (int d=first;d<first+3;++d)
                    if (o.components[d]) out<<row.request.nodeId<<", "<<d+1<<", "<<number(component(row.values[i],d))<<"\r\n";
            out<<"\r\n";
        };
        if (hasForce) writeGroup(0);
        if (hasMoment) writeGroup(3);
    }
    out<<"*end*\r\n";
}

} // namespace

bool nativeLoadSeries(const NativeMotionInput& input,const RigidResult& result,const NativeLoadSource& source,
                      NativeLoadEnd end,std::vector<NativeLoadSample>& samples,QString& error)
{
    try{auto next=series(input,result,source,end);samples=std::move(next);error.clear();return true;}
    catch(const std::exception& exception){error=QString::fromUtf8(exception.what());return false;}
}

std::vector<NativeLoadChoice> nativeLoadChoices(const NativeMotionInput& input,const RigidResult& result)
{
    if (input.scenario.id!=result.scenarioId || result.frames.empty()) return {};
    std::vector<NativeLoadChoice> rows;
    std::set<std::tuple<QString,int,QString>> keys;
    for (const auto& ch:result.channels)
        if (ch.components==3 && ch.values.size()==result.frames.size()*3) keys.emplace(ch.sourceType,ch.sourceId,ch.variable);
    for (const auto& t:sourceTypes()) {
        for (const auto& v:input.document.collection(t.first)) {
            const auto def=v.toObject();
            const int id=def["id"].toInt(-1);
            if (id<0 || !def.value("enabled").toBool(true)) continue;
            const bool cable=t.first=="flexibleCables" || t.first=="pulleyCables";
            const int additional=t.first=="flexibleCables" ? def["waypoints"].toArray().size():
                               t.first=="pulleyCables"?def["pulleys"].toArray().size():0;
            for (int n=0;n<=additional;++n) {
                const NativeLoadSource s{t.first,id,n};
                auto issue=unsupported(s,def);
                if (!issue.isEmpty() && n) continue;
                const auto has=[&](const QString& field) {return field.isEmpty() || keys.count({s.collection,s.id,field})!=0;};
                bool missingPoint=false;
                const auto side=[&](NativeLoadEnd end)->QString {
                    const auto label=bodyLabel(input,s,def,end);
                    if (label.isEmpty()) return {};
                    if (jointSource(s.collection)) {
                        const bool effort=effortSource(s,def);
                        if (!has(effort?"ActuationForce":"ReactionForce") ||
                            !has(effort?"ActuationTorque":"ReactionTorque")) return {};
                        const bool drive=s.collection=="drives";
                        if (!keys.count({drive?QStringLiteral("joints"):s.collection,drive?def["targetJointId"].toInt(-1):id,"Position"}) ||
                            !keys.count({drive?QStringLiteral("joints"):s.collection,drive?def["targetJointId"].toInt(-1):id,"PositionJ"}))
                            return {};
                    } else {
                        const auto k=fields(s,def,end);
                        if (cable && !has(k.point)) missingPoint=true;
                        if (!has(k.point) || !has(k.force) || !has(k.torque)) return {};
                    }
                    return label;
                };
                const auto a=side(NativeLoadEnd::I), b=side(NativeLoadEnd::J);
                if (a.isEmpty() && b.isEmpty() && issue.isEmpty()) {
                    if (!validSide(s,def,NativeLoadEnd::I) && !validSide(s,def,NativeLoadEnd::J)) continue;
                    issue=missingPoint?QStringLiteral("结果未保存安装点，请重新求解。"):QStringLiteral("缺少完整的逐帧载荷。");
                }
                QString type=t.second;
                if (t.first=="vectorForces")
                    type=def["loadType"]=="Aerodynamic"?QStringLiteral("气动力"):
                         def["loadType"]=="Torque"?QStringLiteral("力矩"):QStringLiteral("矢量力");
                rows.push_back({s,type,sourceName(s,def),a,b,issue});
            }
        }
    }
    return rows;
}

bool previewNativeLoadBatch(const NativeMotionInput& input,const RigidResult& result,
                            const std::vector<NativeLoadRequest>& requests,const NativeLoadExportOptions& options,
                            NativeLoadPreview& preview,QString& error)
{
    try {
        auto loads=prepareLoads(input,result,requests,options);
        NativeLoadPreview next;
        next.frameIndex=options.frames==NativeLoadFrames::All?
            std::min(options.frameIndex,loads.frames.back()):loads.frames.front();
        next.peak=loads.peak;
        next.frames=std::move(loads.frames);
        for (const auto& row:loads.sources) next.samples.push_back(row.values[next.frameIndex]);
        preview=std::move(next);
        error.clear();
        return true;
    } catch (const std::exception& e) {
        error=QString::fromUtf8(e.what());
        preview={};
        return false;
    }
}

bool exportNativeLoadBatch(const QString& path,const NativeMotionInput& input,const RigidResult& result,
                           const std::vector<NativeLoadRequest>& requests,const NativeLoadExportOptions& options,QString& error)
{
    try {
        const auto b=prepareLoads(input,result,requests,options);
        QString text;
        QTextStream out(&text);
        out.setLocale(QLocale::c());
        switch (options.format) {
        case NativeLoadFormat::Csv: writeCsv(out,b,options); break;
        case NativeLoadFormat::BulkInclude:
        case NativeLoadFormat::NastranBdf: writeBulk(out,b,options); break;
        case NativeLoadFormat::AbaqusInp: writeInp(out,b,options); break;
        case NativeLoadFormat::AnsysCdb: writeCommands(out,b,options); break;
        case NativeLoadFormat::MxSimMx: writeMx(out,b,options); break;
        default: fail(QStringLiteral("请选择载荷文件格式。"));
        }
        out.flush();
        if (out.status()!=QTextStream::Ok) fail(QStringLiteral("无法完整生成载荷文件。"));
        writeAtomic(path,text.toUtf8());
        error.clear();
        return true;
    } catch (const std::exception& e) {error=QString::fromUtf8(e.what());return false;}
}

bool exportNativeLoads(const QString& path,const NativeMotionInput& input,const RigidResult& result,
                       const NativeLoadSource& source,const NativeLoadExportOptions& options,QString& error)
{
    return exportNativeLoadBatch(path,input,result,{{source,options.end,options.nodeId}},options,error);
}

bool buildNativeLoadCases(const NativeMotionInput& input,const RigidResult& result,const NativeLoadCaseOptions& options,
                          QJsonObject& output,QString& error)
{
    try{
        validateResult(input,result);
        if(options.peaksPerSignal<=0||options.peaksPerSignal>32||!std::isfinite(options.mergeTolerance)||options.mergeTolerance<0)
            fail(QStringLiteral("极值数量必须为 1–32，时刻合并容差必须为非负秒数。"));
        if(options.jointIds.empty()||options.analysisBodyId<0||input.document.entity("bodies",options.analysisBodyId).isEmpty())
            fail(QStringLiteral("请选择分析运动体及其关联运动副。"));
        struct Joint {
            int id;
            QJsonObject definition;
            NativeLoadEnd end;
            std::vector<NativeLoadSample> samples;
            std::vector<Vector3d> measuredTorques;
            double momentScale=0.;
        };
        std::vector<Joint> joints;std::set<int> uniqueIds;
        for(int id:options.jointIds){
            if(!uniqueIds.insert(id).second)fail(QStringLiteral("工况运动副列表含重复编号。"));
            const auto source=definition(input,{"joints",id});NativeLoadEnd end;
            if(source.value("actionBodyId").toInt(-1)==options.analysisBodyId)end=NativeLoadEnd::I;
            else if(source.value("baseBodyId").toInt(-1)==options.analysisBodyId)end=NativeLoadEnd::J;
            else fail(QStringLiteral("运动副 %1 不连接所选分析体。").arg(id));
            joints.push_back({id,source,end,{},{},0.});
            joints.back().samples=series(input,result,{"joints",id},end,&joints.back().momentScale);
            joints.back().measuredTorques.reserve(result.frames.size());
        }
        // 同一刚体的各铰点先统一回到首帧，再在写出的坐标轴上寻找极值。
        for (const auto& body:result.flexBodies)
            if (body.bodyId==options.analysisBodyId)
                fail(QStringLiteral("分析体包含柔性变形，请按连接点导出逐帧载荷。"));
        const auto& initialBody=bodyState(result.frames.front(),options.analysisBodyId);
        const auto initialQ=quaternion(initialBody.rotation);
        for (std::size_t k=0;k<result.frames.size();++k) {
            const auto& current=bodyState(result.frames[k],options.analysisBodyId);
            const auto inverse=(quaternion(current.rotation)*initialQ.conjugate()).conjugate();
            for (auto& joint:joints) {
                auto& load=joint.samples[k];
                const Vec f=inverse*vector(load.forceN), m=inverse*vector(load.torqueNmm);
                const Vec reference=vector(joint.samples.front().pointMm);
                const Vec point=vector(initialBody.positionMm)+inverse*(vector(load.pointMm)-vector(current.positionMm));
                // 结构接收端按运动副保存一个参考节点。先换到该点再筛峰和写分量，避免接收端漏算力臂。
                Vec arm=point-reference;
                const double span=std::max({1.,reference.norm(),vector(load.pointMm).norm(),vector(current.positionMm).norm(),
                                               vector(initialBody.positionMm).norm()});
                if (!k || arm.norm()<=64.*std::numeric_limits<double>::epsilon()*span) arm.setZero();
                const Vec lever=arm.cross(f);
                joint.momentScale=std::max({joint.momentScale,magnitude(array(m)),magnitude(array(lever))});
                const Vec shifted=m+lever;
                if (!f.allFinite() || !m.allFinite() || !point.allFinite() || !std::isfinite(span) ||
                    !std::isfinite(f.norm()) || !std::isfinite(m.norm()) || !std::isfinite(shifted.norm()))
                    fail(QStringLiteral("无法将载荷转换到构件初始姿态。"));
                if (k) load.pointMm=array(point);
                load.forceN=array(f);
                joint.measuredTorques.push_back(array(m));
                load.torqueNmm=array(shifted);
            }
        }
        std::map<std::size_t,std::set<std::size_t>> candidates;
        for(std::size_t ji=0;ji<joints.size();++ji){
            const auto& samples=joints[ji].samples;
            for(int component=0;component<8;++component){
                const auto value=[component](const NativeLoadSample& load){
                    if(component<3)return load.forceN[component];if(component==3)return magnitude(load.forceN);
                    if(component<7)return load.torqueNmm[component-4];return magnitude(load.torqueNmm);
                };
                std::vector<std::pair<double,std::size_t>> peaks;
                const bool signedComponent=component!=3 && component!=7;
                double norm=component<4?0.:joints[ji].momentScale;
                for (const auto& x:samples)
                    norm=std::max(norm,magnitude(component<4?x.forceN:x.torqueNmm));
                if (!std::isfinite(norm)) fail(QStringLiteral("载荷量级超出有效范围。"));
                if (norm==0.) continue;
                const double tolerance=64.*std::numeric_limits<double>::epsilon()*norm;
                if (options.includeBoundaryPeaks) {
                    // 平台只保留最早帧。恒载保留首帧，零通道不参与候选。
                    for (std::size_t first=0;first<samples.size();) {
                        const double x=value(samples[first]);
                        auto last=first;
                        while (last+1<samples.size() && std::abs(value(samples[last+1])-x)<=tolerance) ++last;
                        const bool maximum=(!first || x>value(samples[first-1])) &&
                                           (last+1==samples.size() || x>value(samples[last+1]));
                        const bool minimum=signedComponent && (!first || x<value(samples[first-1])) &&
                                           (last+1==samples.size() || x<value(samples[last+1]));
                        if ((maximum || minimum) && std::abs(x)>tolerance) peaks.emplace_back(std::abs(x),first);
                        first=last+1;
                    }
                } else {
                    for(std::size_t frame=1;frame+1<samples.size();++frame){
                        const double a=value(samples[frame-1]),b=value(samples[frame]),c=value(samples[frame+1]);
                        if ((b-a>tolerance && b-c>tolerance) ||
                            (signedComponent && a-b>tolerance && c-b>tolerance))
                            peaks.emplace_back(std::abs(b),frame);
                    }
                }
                std::sort(peaks.begin(),peaks.end(),[](const auto& a,const auto& b){return a.first!=b.first?a.first>b.first:a.second<b.second;});
                const auto count=std::min(peaks.size(),static_cast<std::size_t>(options.peaksPerSignal));
                for(std::size_t peak=0;peak<count;++peak)candidates[peaks[peak].second].insert(ji);
            }
        }
        if (candidates.empty()) fail(options.includeBoundaryPeaks?
            QStringLiteral("所选运动副的载荷均为零，请检查作用端或选择其他运动副。"):
            QStringLiteral("没有严格内部极值，请勾选包含首尾帧和平台峰值，或直接指定帧。"));
        std::vector<std::pair<std::size_t,std::set<std::size_t>>> merged;
        for(const auto& candidate:candidates){
            if(!merged.empty()&&result.frames[candidate.first].seconds-result.frames[merged.back().first].seconds<=options.mergeTolerance)
                merged.back().second.insert(candidate.second.begin(),candidate.second.end());
            else merged.push_back(candidate);
        }
        QJsonArray cases;int ordinal=1;
        for(const auto& selected:merged){
            const auto frame=selected.first;
            QJsonArray loads;
            for(std::size_t ji=0;ji<joints.size();++ji){
                if(!options.synchronized&&!selected.second.count(ji))continue;
                const auto& joint=joints[ji];const auto& load=joint.samples[frame];
                const Vec force=vector(load.forceN),torque=vector(load.torqueNmm);
                const auto& reference=joint.samples.front().pointMm;
                QJsonObject components{{"FX",force.x()},{"FY",force.y()},{"FZ",force.z()},{"FM",force.norm()},
                    {"TX",torque.x()},{"TY",torque.y()},{"TZ",torque.z()},{"TM",torque.norm()}};
                loads.append(QJsonObject{{"jointId",joint.id},{"jointName",joint.definition.value("name")},
                    {"bodyId",options.analysisBodyId},{"end",joint.end==NativeLoadEnd::I?"I":"J"},
                    {"actionPoint",json(reference)},{"sourceActionPoint",json(load.pointMm)},
                    {"sourceTorqueNmm",json(joint.measuredTorques[frame])},{"components",components}});
            }
            cases.append(QJsonObject{{"name",QStringLiteral("LC_%1").arg(ordinal++)},{"timeSeconds",result.frames[frame].seconds},
                {"frameIndex",static_cast<int>(frame)},{"loads",loads}});
        }
        const auto parts=[&](int id){QJsonArray values;for(int part:input.document.bodyPartBindings.value(id))values.append(part);return values;};
        std::set<int> bodyIds{options.analysisBodyId};QJsonArray jointData;
        for(const auto& joint:joints){
            const int action=joint.definition.value("actionBodyId").toInt(-1),base=joint.definition.value("baseBodyId").toInt(-1);
            bodyIds.insert(action);bodyIds.insert(base);
            jointData.append(QJsonObject{{"id",joint.id},{"name",joint.definition.value("name")},{"type",joint.definition.value("jointType")},
                {"actionBodyId",action},{"baseBodyId",base},{"actionBodyPartIds",parts(action)},{"baseBodyPartIds",parts(base)},
                {"actionPoint",json(joint.samples.front().pointMm)}});
        }
        QJsonArray bodies;
        for(int id:bodyIds)if(id>=0){const auto body=input.document.entity("bodies",id);bodies.append(QJsonObject{{"id",id},{"name",body.value("name")},{"partIds",parts(id)},{"isFixed",body.value("isFixed")}});}
        const auto analysis=input.document.entity("bodies",options.analysisBodyId);
        QJsonObject source{{"scenarioId",input.scenario.id},{"scenarioName",input.scenario.name},
            {"analysisBodyId",options.analysisBodyId},{"analysisBodyName",analysis.value("name")},
            {"peaksPerSignal",options.peaksPerSignal},{"mergeTolerance",options.mergeTolerance},
            {"includeBoundaryPeaks",options.includeBoundaryPeaks},{"peakCoordinates","bodyInitial"},{"momentReference","initialJointPoint"},
            {"referenceTimeSeconds",result.frames.front().seconds},{"lastTimeSeconds",result.frames.back().seconds},
            {"runId",result.runId},{"complete",result.complete()}};
        QJsonObject info{{"format","MxMotionLoadCases"},{"version",1},
            {"method",options.synchronized?"synchronizedLinkLoads":"extremeJointsOnly"},
            {"units","length=mm; force=N; moment=N*mm; time=s"},
            {"unitSystem",QJsonObject{{"length","mm"},{"force","N"},{"moment","N*mm"},{"time","s"}}},
            {"coordinateSystem","bodyInitial"},{"source",source},
            {"forceConvention","Physical constraint wrench on analysisBodyId. Components are about the fixed initial joint point. The original moment at sourceActionPoint is sourceTorqueNmm."},
            {"description",options.synchronized?"All selected joint loads evaluated at each merged extremum time.":"Only joints contributing an extremum evaluated at each merged time."}};
        output=QJsonObject{{"info",info},{"bodies",bodies},{"joints",jointData},{"cases",cases}};error.clear();return true;
    }catch(const std::exception& exception){error=QString::fromUtf8(exception.what());return false;}
}

namespace {
struct CaseReference {
    int joint=-1;
    int node=0;
    Vec point;
    QStringList surfaces;
};

struct CaseWrench {
    std::size_t ref;
    Vec force;
    Vec moment;
};
struct CaseStep {
    double time;
    int frame;
    std::vector<CaseWrench> values;
};
struct CaseDeck {
    std::vector<CaseReference> refs;
    std::vector<CaseStep> steps;
};

Vec casePoint(const QJsonObject& row)
{
    const auto xyz=row.value("actionPoint").toArray();
    if (xyz.size()!=3 || !xyz[0].isDouble() || !xyz[1].isDouble() || !xyz[2].isDouble())
        fail(QStringLiteral("作用点应含三个坐标分量。"));
    const Vec point(xyz[0].toDouble(),xyz[1].toDouble(),xyz[2].toDouble());
    if (!point.allFinite()) fail(QStringLiteral("作用点坐标无效。"));
    return point;
}

CaseDeck decodeCases(const QJsonObject& doc)
{
    const auto info=doc["info"].toObject();
    const auto source=info["source"].toObject();
    const int bid=source["analysisBodyId"].toInt(-1);
    if (info["format"].toString()!="MxMotionLoadCases" || info["version"].toInt()!=1 || bid<0)
        fail(QStringLiteral("请选择有效的构件静力工况文件。"));
    const auto unit=info["unitSystem"].toObject();
    if (info["coordinateSystem"].toString()!="bodyInitial" ||
        unit["length"].toString()!="mm" || unit["time"].toString()!="s" ||
        unit["moment"].toString()!="N*mm" || unit["force"].toString()!="N")
        fail(QStringLiteral("工况应使用构件首帧坐标和 mm、N、N·mm、s 单位。"));
    const bool fixed=source["momentReference"].toString()=="initialJointPoint";
    if (source.contains("momentReference") && !fixed)
        fail(QStringLiteral("文件未说明有效的力矩参考点，请重新导出构件工况。"));
    const bool sync=info["method"].toString()=="synchronizedLinkLoads";
    if (!sync && info["method"].toString()!="extremeJointsOnly")
        fail(QStringLiteral("工况筛选方式无效。"));
    int matches=0;
    for (const auto& v:doc["bodies"].toArray())
        if (v.toObject()["id"].toInt(-1)==bid) ++matches;
    if (matches!=1) fail(QStringLiteral("工况文件中分析构件缺失或重复。"));
    CaseDeck result;
    std::map<int,std::size_t> index;
    std::vector<QString> ends;
    for (const auto& v:doc["joints"].toArray()) {
        const auto row=v.toObject();
        const int id=row["id"].toInt(-1);
        const bool i=row["actionBodyId"].toInt(-1)==bid;
        const bool j=row["baseBodyId"].toInt(-1)==bid;
        if (id<0 || !index.emplace(id,result.refs.size()).second || i==j)
            fail(QStringLiteral("工况文件中运动副编号重复或连接关系无效。"));
        result.refs.push_back({id,0,casePoint(row),{}});
        ends.emplace_back(i?"I":"J");
    }
    if (result.refs.empty()) fail(QStringLiteral("工况文件中未找到连接分析构件的运动副。"));
    for (const auto& v:doc["cases"].toArray()) {
        const auto row=v.toObject();
        CaseStep step{row["timeSeconds"].toDouble(-1.),row["frameIndex"].toInt(-1),{}};
        if (step.time<0. || !std::isfinite(step.time) || step.frame<0 ||
            (!result.steps.empty() && (step.time<=result.steps.back().time || step.frame<=result.steps.back().frame)))
            fail(QStringLiteral("工况的时间和帧号应非负且逐帧递增。"));
        std::set<int> seen;
        for (const auto& l:row["loads"].toArray()) {
            const auto item=l.toObject();
            const int id=item["jointId"].toInt(-1);
            const auto it=index.find(id);
            if (it==index.end() || !seen.insert(id).second ||
                item["bodyId"].toInt(-1)!=bid || item["end"].toString()!=ends[it->second])
                fail(QStringLiteral("第 %1 号运动副的受力端、所属构件或载荷条数有误。").arg(id));
            const auto c=item["components"].toObject();
            const auto field=[&](const QString& key) {
                if (!c[key].isDouble() || !std::isfinite(c[key].toDouble()))
                    fail(QStringLiteral("运动副 %1 的 %2 分量缺失或无效。").arg(id).arg(key));
                return c[key].toDouble();
            };
            const Vec force(field("FX"),field("FY"),field("FZ"));
            const Vec moment(field("TX"),field("TY"),field("TZ"));
            // 参考节点固定在首帧。作用点可移动，变换后须保持关于同一原点的合力矩。
            const Vec displacement=casePoint(item)-result.refs[it->second].point;
            if (fixed && !displacement.isZero(0.))
                fail(QStringLiteral("运动副 %1 的作用点与声明的固定参考点不一致。").arg(id));
            const Vec shifted=moment+displacement.cross(force);
            if (!std::isfinite(force.norm()) || !std::isfinite(shifted.norm())) fail(QStringLiteral("参考节点处的力矩超出有效范围。"));
            step.values.push_back({it->second,force,shifted});
        }
        if (seen.empty() || (sync && seen.size()!=index.size()))
            fail(QStringLiteral("第 %1 帧缺少运动副载荷。").arg(step.frame+1LL));
        result.steps.push_back(std::move(step));
    }
    if (result.steps.empty()) fail(QStringLiteral("工况文件不含载荷时刻。"));
    return result;
}

// 有意只接受单层结构模型中未加引号的面名，避免把几何编号或关键字写入输入文件。
void assignTargets(CaseDeck& deck,const NativeCaseMapping& mapping)
{
    const bool inp=mapping.format==NativeLoadFormat::AbaqusInp;
    if (!inp && mapping.format!=NativeLoadFormat::MxSimMx)
        fail(QStringLiteral("请选择 MX 参考节点载荷或 INP 分布耦合。"));
    if (mapping.targets.empty()) fail(QStringLiteral("请至少选择一个运动副。"));
    const int limit=inp?999999999:std::numeric_limits<int>::max();
    if (mapping.firstNode<1 || mapping.targets.size()>static_cast<std::size_t>(limit-mapping.firstNode+1))
        fail(QStringLiteral("参考节点编号超出有效范围。"));
    const QRegularExpression label(QStringLiteral("\\A[A-Za-z][A-Za-z0-9_-]{0,79}\\z"));
    std::set<QString> surfaces;
    std::set<std::size_t> occupied;
    std::set<std::size_t> active;
    for (const auto& step:deck.steps) for (const auto& w:step.values) active.insert(w.ref);
    for (std::size_t ti=0;ti<mapping.targets.size();++ti) {
        const auto& target=mapping.targets[ti];
        const auto it=std::find_if(deck.refs.begin(),deck.refs.end(),
                             [&](const auto& r) {return r.joint==target.jointId;});
        if (it==deck.refs.end() || !occupied.insert(std::size_t(it-deck.refs.begin())).second)
            fail(QStringLiteral("所选运动副编号不存在或重复。"));
        // 仅保留极值来源时，无峰的运动副没有载荷。不为它建立孤立参考节点。
        if (!active.count(std::size_t(it-deck.refs.begin()))) {
            if (!target.surfaces.isEmpty()) fail(QStringLiteral("所选运动副 %1 在文件中没有载荷。").arg(target.jointId));
            continue;
        }
        it->node=mapping.firstNode+static_cast<int>(ti);
        if (inp==target.surfaces.isEmpty())
            fail(inp?QStringLiteral("请为运动副 %1 指定结构模型的承载面。").arg(it->joint):
                     QStringLiteral("MX 仅导出参考节点载荷，请在结构模型中设置耦合。"));
        for (const auto& raw:target.surfaces) {
            const auto name=raw.trimmed();
            if (!label.match(name).hasMatch())
                fail(QStringLiteral("承载面名应以字母开头，仅含字母、数字、下划线和短横线，最多 80 个字符。"));
            if (!surfaces.insert(name.toUpper()).second)
                fail(QStringLiteral("承载面 %1 重复。请核对分配关系。").arg(name));
            it->surfaces.push_back(name);
        }
    }
    for (const auto& r:deck.refs)
        if (r.surfaces.size()>1 && surfaces.count(QString("MX_LOAD_UNION_%1").arg(r.node)))
            fail(QStringLiteral("合并面名与输入重名，请更换起始节点号。"));
    for (auto& step:deck.steps) {
        auto& a=step.values;
        a.erase(std::remove_if(a.begin(),a.end(),[&](const auto& v){return !deck.refs[v.ref].node;}),a.end());
    }
    auto& all=deck.steps;
    all.erase(std::remove_if(all.begin(),all.end(),[](const auto& s){return s.values.empty();}),all.end());
    if (all.empty()) fail(QStringLiteral("所选运动副没有可导出的载荷。"));
}

void caseInp(QTextStream& out,const CaseDeck& deck)
{
    // 包含段依赖宿主网格上的真实单元承载面。每个时刻替换上一步的集中载荷。
    out<<"** Structural load fragment for flat 3D models, mm N N*mm s, initial pose\n"
       <<"** Place after the element surfaces and before the first step.\n"
       <<"** OP=NEW replaces ALL concentrated loads in each static step.\n*NODE\n";
    for (const auto& r:deck.refs) if (r.node) {
        out<<r.node<<", "<<number(r.point.x())<<", "<<number(r.point.y())<<", "<<number(r.point.z())<<'\n';
    }
    for (const auto& r:deck.refs) if (r.node) {
        auto surface=r.surfaces.front();
        if (r.surfaces.size()>1) {
            surface=QString("MX_LOAD_UNION_%1").arg(r.node);
            out<<"*SURFACE, NAME="<<surface<<", COMBINE=UNION\n";
            for (const auto& part:r.surfaces) out<<part<<'\n';
        }
        out<<"** Joint "<<r.joint<<"\n*COUPLING, CONSTRAINT NAME=MX_LOAD_REF_"<<r.node
           <<", REF NODE="<<r.node<<", SURFACE="<<surface<<"\n*DISTRIBUTING\n1, 6\n";
    }
    std::size_t k=0;
    for (const auto& step:deck.steps) {
        out<<"** Frame "<<step.frame<<" Time "<<number(step.time)<<" s\n*STEP, NAME=MX_LOAD_"
           <<++k<<"\n*STATIC\n*CLOAD, OP=NEW\n";
        for (const auto& v:step.values)
            for (int d=0;d<6;++d)
                out<<deck.refs[v.ref].node<<", "<<d+1<<", "<<number(d<3?v.force[d]:v.moment[d-3])<<'\n';
        out<<"*END STEP\n";
    }
}

void caseMx(QTextStream& out,const CaseDeck& deck)
{
    out<<"*implicit_analysis\r\n";
    int k=0;
    for (const auto& step:deck.steps) {
        const auto name=QString("MB_%1_t%2s").arg(++k).arg(number(step.time));
        out<<"*subcase, name = \""<<name<<"\"\r\n*analysis, type = linearstatic, inrel = -2\r\n*load\r\n";
        for (const auto& v:step.values) {
            const int id=deck.refs[v.ref].joint;
            out<<"\"MB_C"<<k<<"_J"<<id<<"_F\", 1\r\n"
               <<"\"MB_C"<<k<<"_J"<<id<<"_M\", 1\r\n";
        }
        out<<"\r\n";
    }
    out<<"*node\r\n";
    for (const auto& r:deck.refs) if (r.node)
        out<<r.node<<", "<<number(r.point.x())<<", "<<number(r.point.y())<<", "<<number(r.point.z())<<"\r\n";
    out<<"\r\n";
    k=0;
    for (const auto& step:deck.steps) {
        ++k;
        for (const auto& v:step.values) {
            const auto& r=deck.refs[v.ref];
            out<<"*nodalload, type = force, name = \"MB_C"<<k<<"_J"<<r.joint<<"_F\"\r\n";
            for (int d=0;d<3;++d) out<<r.node<<", "<<d+1<<", "<<number(v.force[d])<<"\r\n";
            out<<"\r\n*nodalload, type = moment, name = \"MB_C"<<k<<"_J"<<r.joint<<"_M\"\r\n";
            for (int d=0;d<3;++d) out<<r.node<<", "<<d+4<<", "<<number(v.moment[d])<<"\r\n";
            out<<"\r\n";
        }
    }
    out<<"*end*\r\n";
}
} // namespace

bool validateNativeCaseDocument(const QJsonObject& document,QString& error)
{
    try {decodeCases(document);error.clear();return true;}
    catch (const std::exception& e) {error=QString::fromUtf8(e.what());return false;}
}

bool normalizeNativeCaseDocument(QJsonObject& document,QString& error)
{
    try {
        const auto deck=decodeCases(document);
        auto info=document["info"].toObject();
        auto source=info["source"].toObject();
        if (source["momentReference"].toString()=="initialJointPoint") {error.clear();return true;}

        // 早期文件按各时刻实际作用点给出力矩。接收模型只在初始铰点创建一个参考节点。
        // 复用导出路径已经计算的力矩，整组成功后再替换文档，重复打开不二次移矩。
        auto steps=document["cases"].toArray();
        for (int k=0;k<steps.size();++k) {
            auto frame=steps.at(k).toObject();
            auto loads=frame["loads"].toArray();
            for (int j=0;j<loads.size();++j) {
                auto l=loads.at(j).toObject();
                auto c=l["components"].toObject();
                const auto& v=deck.steps[k].values[j];
                l["sourceActionPoint"]=l.value("actionPoint");
                l["sourceTorqueNmm"]=QJsonArray{c.value("TX"),c.value("TY"),c.value("TZ")};
                l["actionPoint"]=json(array(deck.refs[v.ref].point));
                c["TX"]=v.moment.x();c["TY"]=v.moment.y();c["TZ"]=v.moment.z();
                c["TM"]=v.moment.norm();c["FM"]=v.force.norm();
                l["components"]=c;
                loads[j]=l;
            }
            frame["loads"]=loads;
            steps[k]=frame;
        }
        source["momentReference"]="initialJointPoint";
        info["source"]=source;
        info["forceConvention"]="Physical constraint wrench on analysisBodyId. Components are about the fixed initial joint point.";
        auto normalized=document;
        normalized["info"]=info;
        normalized["cases"]=steps;
        document=std::move(normalized);
        error.clear();return true;
    } catch (const std::exception& e) {
        error=QString::fromUtf8(e.what());
        return false;
    }
}

bool saveNativeCaseDocument(const QString& path,const QJsonObject& document,QString& error)
{
    if (!validateNativeCaseDocument(document,error)) return false;
    try {
        writeAtomic(path,QJsonDocument(document).toJson(QJsonDocument::Indented));
        return true;
    } catch (const std::exception& e) {error=QString::fromUtf8(e.what());return false;}
}

bool exportNativeCaseDocument(const QString& path,const QJsonObject& document,
                              const NativeCaseMapping& mapping,QString& error)
{
    try {
        auto deck=decodeCases(document);
        assignTargets(deck,mapping);
        QString text;
        QTextStream out(&text);
        out.setLocale(QLocale::c());
        if (mapping.format==NativeLoadFormat::MxSimMx) caseMx(out,deck);
        else caseInp(out,deck);
        out.flush();
        writeAtomic(path,text.toUtf8());
        error.clear();return true;
    } catch (const std::exception& e) {error=QString::fromUtf8(e.what());return false;}
}

bool exportNativeLoadCases(const QString& path,const NativeMotionInput& input,const RigidResult& result,
                           const NativeLoadCaseOptions& options,QString& error)
{
    QJsonObject document;
    return buildNativeLoadCases(input,result,options,document,error) && saveNativeCaseDocument(path,document,error);
}

bool exportNativeLoadCasesMx(const QString& path,const NativeMotionInput& input,const RigidResult& result,
                             const NativeLoadCaseOptions& options,int baseRefNodeId,QString& error)
{
    QJsonObject document;
    if (!buildNativeLoadCases(input,result,options,document,error)) return false;
    NativeCaseMapping mapping;
    mapping.firstNode=baseRefNodeId;
    for (int id:options.jointIds) mapping.targets.push_back({id,{}});
    return exportNativeCaseDocument(path,document,mapping,error);
}

} // namespace MotionOcc
