#include "NativeAlgebraicBodies.h"
#include <QMap>
#include <QSet>
#include <Eigen/Geometry>
#include <Eigen/QR>
#include <cmath>
#include <vector>

namespace MxMotionExt {

bool hasAlgebraicInertia(const QJsonObject& body)
{
    if (!body.value("constraintOnlyInertia").toBool() || body.value("isFixed").toBool() ||
        !body.value("isCustomMassProps").toBool()) return false;
    const auto inertia=body.value("inertia").toArray();
    const double mass=body.value("mass").toDouble(-1.);
    if (inertia.size()!=6 || !std::isfinite(mass) || mass<0.) return false;
    for (const auto& component:inertia) if (!component.isDouble() || component.toDouble()!=0.) return false;
    return true;
}

namespace {
using V=Eigen::Vector3d;
V direction(const QJsonValue& value)
{
    const auto o=value.toObject();
    return {o["x"].toDouble(),o["y"].toDouble(),o["z"].toDouble()};
}
struct FreeAxes {
    int translation=-1,rotation=-1;
    V center=V::Zero();
};
}

QString checkAlgebraicInertia(const QJsonArray& bodies,const QJsonArray& joints,const QJsonArray& drives,int* count)
{
    // 对质量矩阵零空间取约束雅可比的列。若仍有非零零空间，速度和反力均不能由现有模型确定。
    QMap<int,FreeAxes> axes;
    int columns=0;
    QSet<int> existing;
    for (const auto& item:bodies) {
        const auto b=item.toObject();
        if (!b.value("enabled").toBool(true)) continue;
        const int id=b.value("id").toInt(-1);
        existing.insert(id);
        if (!hasAlgebraicInertia(b)) continue;
        FreeAxes row;
        row.center=direction(b.value("centerOfMass"));
        if (b.value("mass").toDouble()==0.) {row.translation=columns;columns+=3;}
        row.rotation=columns;columns+=3;
        axes.insert(id,row);
    }
    if (count) *count=axes.size();
    if (!columns) return {};
    if (columns>768) return QStringLiteral("无惯量方向超过 768 个，请拆分模型后检查各组导向约束");
    QMap<int,QString> driven;
    for (const auto& item:drives) {
        const auto d=item.toObject();
        if (!d.value("enabled").toBool(true) || d.value("driveType").toString()!="JointDrive" ||
            d.contains("activation") || d.contains("sequenceId")) continue;
        driven[d.value("targetJointId").toInt(-1)]=d.value("motionType").toString();
    }
    std::vector<Eigen::VectorXd> rows;
    for (const auto& item:joints) {
        const auto j=item.toObject();
        const int i=j.value("actionBodyId").toInt(-1),k=j.value("baseBodyId").toInt(-1);
        if (!j.value("enabled").toBool(true) || i==k || (!axes.contains(i) && !axes.contains(k)) ||
            (i>=0 && !existing.contains(i)) || (k>=0 && !existing.contains(k))) continue;
        if (rows.size()>4096) return QStringLiteral("无惯量部件涉及的约束过多，请分组检查");
        const auto type=j.value("jointType").toString();
        const V point=direction(j.value("origin"));
        V z=direction(j.value("axis"));
        if (!(z.norm()>1.e-12)) continue;
        z.normalize();
        const V x=z.unitOrthogonal(),y=z.cross(x);
        const auto equation=[&](const V& axis,bool angle) {
            Eigen::VectorXd row=Eigen::VectorXd::Zero(columns);
            const auto end=[&](int id,double sign) {
                const auto it=axes.constFind(id);
                if (it==axes.cend()) return;
                if (!angle && it->translation>=0) row.segment<3>(it->translation)=sign*axis;
                const V spin=angle?axis:(point-it->center).cross(axis);
                row.segment<3>(it->rotation)=sign*spin;
            };
            end(i,1.);end(k,-1.);
            if (row.norm()>1.e-12) rows.push_back(row.normalized());
        };
        const bool pin=type=="Hooke" || type=="Universal";
        const bool slide=type=="Cylindrical" || type=="Translational";
        const bool full=type=="Fixed" || type=="Revolute" || type=="Spherical" || pin;
        if (full || slide || type=="PointLine") {equation(x,false);equation(y,false);}
        if (full || type=="PointPlane" || type=="Planar") equation(z,false);
        if (type=="Fixed" || type=="Direction" || type=="Revolute" || slide || type=="Parallel" || type=="Planar") {
            equation(x,true);equation(y,true);
        }
        if (type=="Fixed" || type=="Direction" || type=="Translational") equation(z,true);
        if (pin) equation(direction(j.value("actionPin")).cross(direction(j.value("basePin"))),true);
        const auto mode=driven.value(j.value("id").toInt(-1));
        if (type=="Revolute" && mode=="Rotation") equation(z,true);
        if (type=="Translational" && mode=="Translation") equation(z,false);
    }
    int rank=0;
    if (!rows.empty()) {
        Eigen::MatrixXd a(static_cast<int>(rows.size()),columns);
        for (int n=0;n<a.rows();++n) a.row(n)=rows[n].transpose();
        for (int n=0;n<columns;++n) if (a.col(n).norm()>1.e-12) a.col(n).normalize();
        Eigen::ColPivHouseholderQR<Eigen::MatrixXd> qr(a);
        rank=static_cast<int>(qr.setThreshold(1.e-9).rank());
    }
    if (rank<columns) return QStringLiteral("无惯量部件仍有 %1 个未受约束的速度方向，请补齐质量惯量或定位约束").arg(columns-rank);
    return {};
}

} // namespace MxMotionExt
