#include "MotionReactionBalance.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <Eigen/Geometry>
#include <Eigen/QR>
#include <cmath>

namespace MxMotionExt::Migration {
namespace {
using namespace MotionOcc;
using V=Eigen::Vector3d;
using M=Eigen::Matrix3d;
struct Hinge {
    int id=-1,i=-1,j=-1;
    QString key;
    V x,y;
    const ResultChannel *position=nullptr,*torque=nullptr;
    bool releaseX=false,releaseY=false;
};
V vector(const QJsonValue& field)
{
    const auto o=field.toObject();
    return V(o["x"].toDouble(),o["y"].toDouble(),o["z"].toDouble());
}
M cross(const V& r)
{
    M matrix;
    matrix<<0.,-r.z(),r.y(),r.z(),0.,-r.x(),-r.y(),r.x(),0.;
    return matrix;
}
QString readLog(const QString& path,QVector<Hinge>& hinges,QJsonArray& releases,QByteArray& digest)
{
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly) || file.size()>16*1024*1024)
        return QStringLiteral("请选择 16 MB 以内的约束求解日志");
    const auto bytes=file.read(16*1024*1024+1);
    if (bytes.contains('\0') || bytes.size()!=file.size() || bytes.size()>16*1024*1024)
        return QStringLiteral("日志文件不是完整的文本文件");
    digest=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex();
    const QRegularExpression rule(
        R"(^\s*-?\s*deactivating\s+constraint\s+equation\s+Zi\.([XY])j\s+in\s+([^\s]+)\s*$)",
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpression action(R"(deactivating\s+constraint)",QRegularExpression::CaseInsensitiveOption);
    const auto lines=QString::fromUtf8(bytes).split('\n');
    int blocks=0;
    QString model;
    for (const auto& line:lines) {
        if (line.contains("identified redundant constraints",Qt::CaseInsensitive) && ++blocks>1)
            return QStringLiteral("日志包含多次冗余分析，请选取与本工况对应的一段");
        if (!action.match(line).hasMatch()) continue;
        const auto match=rule.match(line);
        if (!match.hasMatch()) return QStringLiteral("仅支持旋转副的两条轴线正交方程，请核对其余停用项");
        auto full=match.captured(2).toCaseFolded();
        if (full.startsWith('.')) full.remove(0,1);
        const auto parent=full.section('.',0,-2);
        if (!model.isEmpty() && model!=parent) return QStringLiteral("同一日志内出现多个模型或不同的子装配");
        model=parent;
        int found=-1;
        for (int k=0;k<hinges.size();++k) {
            auto name=hinges[k].key.toCaseFolded();
            if (name.startsWith('.')) name.remove(0,1);
            if (full!=name && !(parent=="model" && full.section('.',1)==name.section('.',-1))) continue;
            if (found!=-1) return QStringLiteral("日志中的旋转副名称不唯一");
            found=k;
        }
        if (found<0) return QStringLiteral("日志中的旋转副与本模型不匹配，请核对名称");
        // Zi·Xj 的虚转动方向是 Zi×Xj，即 Yj。Zi·Yj 同理，正负不影响零值条件。
        auto& hinge=hinges[found];
        const bool x=match.captured(1).toUpper()=="X";
        auto& released=x?hinge.releaseY:hinge.releaseX;
        if (released) return QStringLiteral("停用方程重复，请选用单次计算日志");
        released=true;
        releases.append(QJsonObject{{"hinge",hinge.key},{"condition",x?"Zi.Xj":"Zi.Yj"}});
    }
    if (releases.isEmpty()) return QStringLiteral("日志没有列出可识别的旋转副停用方程");
    return {};
}
} // namespace

QString balanceHingeReactions(const NativeMotionDocument& doc,const RigidResult& result,
                              const QString& path,Comparison& output)
{
    const auto recorded=doc.root.value("modelMigration").toObject()["hingeFrames"].toArray();
    if (recorded.isEmpty()) return QStringLiteral("当前工程未保存旋转副端点方向，请重新导入含命名旋转副的模型");
    QMap<int,int> body;
    QSet<int> fixed;
    for (const auto& item:doc.collection("bodies")) {
        const auto b=item.toObject();
        const int id=b["id"].toInt(-1);
        if (id<0 || body.contains(id) || fixed.contains(id)) return QStringLiteral("运动体标识缺失或重复");
        if (b["isFixed"].toBool() || id==0) fixed.insert(id);
        else body.insert(id,body.size());
    }
    QVector<Hinge> hinges;
    QMap<int,int> index;
    for (const auto& v:recorded) {
        const auto local=v.toObject();
        Hinge h;
        h.id=local["joint"].toInt(-1);
        h.i=local["i"].toInt(-1);h.j=local["j"].toInt(-1);
        h.key=local["logName"].toString();
        if (h.key.isEmpty()) h.key=local["key"].toString();
        const auto o=doc.entity("joints",h.id);
        h.x=vector(local["x"]);h.y=vector(local["y"]);
        if (h.id<0 || index.contains(h.id) || h.i==h.j || o["jointType"]!="Revolute" ||
            !o["enabled"].toBool(true) || o["actionBodyId"]!=h.i || o["baseBodyId"]!=h.j ||
            o["axis"]!=local["axis"] || o["origin"]!=local["origin"] ||
            (!body.contains(h.i) && !fixed.contains(h.i)) || (!body.contains(h.j) && !fixed.contains(h.j)) ||
            std::abs(h.x.norm()-1.)>1.e-7 || std::abs(h.y.norm()-1.)>1.e-7 ||
            std::abs(h.x.dot(h.y))>1.e-7 || h.x.cross(h.y).cross(vector(o["axis"])).norm()>1.e-6)
            return QStringLiteral("旋转副已变化或缺少原始方向，不能再套用该日志");
        index.insert(h.id,hinges.size());
        hinges.append(h);
    }
    if (index.size()!=doc.collection("joints").size())
        return QStringLiteral("按日志分配目前只适用于全部由旋转副连接的刚体机构");
    for (const auto& channel:result.channels) {
        if (channel.sourceType!="joints" || !index.contains(channel.sourceId)) continue;
        auto& h=hinges[index.value(channel.sourceId)];
        const bool pos=channel.variable=="PositionJ";
        if (!pos && channel.variable!="ReactionTorque") continue;
        auto& field=pos?h.position:h.torque;
        if (field || channel.components!=3 || channel.values.size()!=3*result.frames.size() ||
            channel.unit!=(pos?"mm":"N·mm")) return QStringLiteral("转轴位置或基端力矩的结果列缺失、重复或单位不符");
        field=&channel;
    }
    for (const auto& h:hinges)
        if (!h.position || !h.torque) return QStringLiteral("请先保存每个旋转副的完整位置和反力矩");
    QByteArray digest;
    QJsonArray releases;
    const auto error=readLog(path,hinges,releases,digest);
    if (!error.isEmpty()) return error;
    const int count=hinges.size(),cols=5*count,rows=6*body.size();
    const int frameCount=output.seconds.size();
    if (count>40 || rows>300 || double(cols)*cols*rows*frameCount>2.e10)
        return QStringLiteral("本次逐帧分配的矩阵规模过大，请缩短工况或减少输出时刻");
    QVector<QVector<double>> adjusted(output.signalsList.size());
    bool any=false;
    for (int k=0;k<output.signalsList.size();++k) {
        const auto& signal=output.signalsList[k];
        if (signal.hinge<0) continue;
        if (!index.contains(signal.hinge) || signal.component<0 || signal.component>2 || signal.values.size()!=frameCount)
            return QStringLiteral("对照分量未对应到唯一的旋转副和方向");
        adjusted[k].resize(frameCount);any=true;
    }
    if (!any) return QStringLiteral("当前工况没有旋转副的反力或反力矩请求");
    double maxForce=0.,maxMoment=0.,maxRelease=0.;
    Eigen::MatrixXd J(rows+releases.size(),cols);
    Eigen::VectorXd rhs(J.rows());
    QVector<V> positions(count),directions(2*count);
    Eigen::ColPivHouseholderQR<Eigen::MatrixXd> qr;
    qr.setThreshold(1.e-9);
    for (int n=0;n<frameCount;++n) {
        const size_t frame=size_t(n)*output.localStride;
        if (frame>=result.frames.size()) return QStringLiteral("日志分配时刻与计算历史不一致");
        QMap<int,M> rotations;
        for (int id:fixed) rotations.insert(id,M::Identity());
        for (const auto& b:result.frames[frame].bodies) {
            if (fixed.contains(b.bodyId)) continue;
            const Eigen::Quaterniond q(b.rotation[0],b.rotation[1],b.rotation[2],b.rotation[3]);
            if (!std::isfinite(q.norm()) || std::abs(q.norm()-1.)>1.e-6)
                return QStringLiteral("无法确定旋转副基端的空间方向");
            rotations.insert(b.bodyId,q.normalized().toRotationMatrix());
        }
        V center=V::Zero();
        for (int k=0;k<count;++k) {
            positions[k]=Eigen::Map<const V>(hinges[k].position->values.data()+3*frame);
            center+=positions[k]/double(count);
        }
        double scale=1.;
        for (const auto& p:positions) scale=std::max(scale,(p-center).norm());
        int row=rows;
        J.setZero();rhs.setZero();
        // 未知量为各 J 端的三向反力增量、两向弯矩增量（按机构长度缩放）。
        // 每个运动体的附加合力及合力矩都必须为零，不能通过改动驱动力消除差异。
        for (int k=0;k<count;++k) {
            const auto& h=hinges[k];
            if (!rotations.contains(h.j)) return QStringLiteral("缺少基体姿态历史，无法恢复正交方向");
            const auto& R=rotations.constFind(h.j).value();
            const auto& pos=positions[k];
            const V arm=(pos-center)/scale;
            directions[k*2]=R*h.x;directions[k*2+1]=R*h.y;
            for (int id:{h.i,h.j}) {
                if (fixed.contains(id)) continue;
                const double sign=id==h.i?-1.:1.;
                const int r=6*body.value(id);
                J.block<3,3>(r,k*5)=sign*M::Identity();
                J.block<3,3>(r+3,k*5)=sign*cross(arm);
                J.block<3,1>(r+3,k*5+3)=sign*directions[k*2];
                J.block<3,1>(r+3,k*5+4)=sign*directions[k*2+1];
            }
            const V torque=Eigen::Map<const V>(h.torque->values.data()+3*frame);
            for (int dir=0;dir<2;++dir) {
                if (!(dir?h.releaseY:h.releaseX)) continue;
                J(row,5*k+3+dir)=1.;
                rhs(row++)=-directions[2*k+dir].dot(torque)/scale;
            }
        }
        if (!J.allFinite() || !rhs.allFinite()) return QStringLiteral("日志分配输入含非有限数值");
        // 验证删减前的零空间维数和停用方程数完全一致，防止欠定、超定或时变奇异。
        qr.compute(J.topRows(rows));
        if (qr.rank()+releases.size()!=cols)
            return QStringLiteral("%1 s 的冗余数与日志不一致，不能套用该分配").arg(output.seconds[n],0,'g',9);
        qr.compute(J);
        if (qr.rank()!=cols) return QStringLiteral("停用方程不足以唯一确定当前机构的反力分配");
        const Eigen::VectorXd delta=qr.solve(rhs);
        const Eigen::VectorXd check=J*delta-rhs;
        if (!delta.allFinite() || !check.allFinite() ||
            check.lpNorm<Eigen::Infinity>()>1.e-8*(1.+rhs.lpNorm<Eigen::Infinity>()))
            return QStringLiteral("反力分配后各运动体的合力或合力矩不平衡");
        for (int b=0;b<rows;b+=6) {
            maxForce=std::max(maxForce,check.segment<3>(b).norm());
            maxMoment=std::max(maxMoment,scale*check.segment<3>(b+3).norm());
        }
        maxRelease=std::max(maxRelease,scale*check.tail(releases.size()).lpNorm<Eigen::Infinity>());
        for (int k=0;k<adjusted.size();++k) {
            if (adjusted[k].isEmpty()) continue;
            const auto& signal=output.signalsList[k];
            const int j=index.value(signal.hinge),component=signal.component;
            const double dv=signal.moment?
                scale*(directions[2*j][component]*delta(5*j+3)+directions[2*j+1][component]*delta(5*j+4)):
                delta(5*j+component);
            adjusted[k][n]=signal.values[n]+signal.factor*dv;
        }
    }
    for (int k=0;k<adjusted.size();++k) {
        if (adjusted[k].isEmpty()) continue;
        auto& s=output.signalsList[k];
        s.original=s.values;s.values=std::move(adjusted[k]);
    }
    output.releasePath=path;
    output.releaseReport={{"file",QFileInfo(path).fileName()},{"sha256",QString::fromLatin1(digest)},
        {"released",releases},{"frames",frameCount},{"maxForceResidualN",maxForce},
        {"maxMomentResidualNmm",maxMoment},{"maxReleaseResidualNmm",maxRelease}};
    return {};
}
} // namespace MxMotionExt::Migration
