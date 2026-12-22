#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableField.h"
#include "CableContour.h"
#include "NativeCableMaterial.h"
#include "motion/fea/CableCycleStudy.h"

#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace MotionOcc::CableField {

using History=motion::fea::CableBendHistory;
enum class Quantity { Utilization, Curvature, Moment, TorsionalMoment, AxialMax, AxialMin, Equivalent };
inline Column source(Quantity q) {
    switch(q) {
    case Quantity::Utilization:
    case Quantity::Curvature: return Curvature;
    case Quantity::Moment: return Bending;
    case Quantity::TorsionalMoment: return Torsion;
    case Quantity::AxialMax: return MaxAxial;
    case Quantity::AxialMin: return MinAxial;
    case Quantity::Equivalent: return Stress;
    }
    return Columns;
}

// 视图仅在所属结果的生命周期内有效。读旧归档时不能由已改变的模型或显示网格反推曲率和限值。
struct View {
    std::array<const ResultChannel*,Columns> table{};
    int id=-1;
    int count=0;
    int frames=0;
    double limit=0.;
    bool valid() const {return id>=0;}
    bool supports(Quantity q) const {
        const auto col=source(q);
        return valid() && col<Columns && table[col] && (q!=Quantity::Utilization || limit>0.);
    }
    const double* row(Column c,int frame) const {
        return table[c]->values.data()+size_t(frame)*count;
    }
    double get(Column c,int frame,int element) const {return row(c,frame)[element];}
    double value(Quantity q,int frame,int element) const {
        const double v=get(source(q),frame,element);
        return q==Quantity::Utilization?motion::fea::cableBendPercent(v,limit):v;
    }
    bool history(const RigidResult& r,History& h) const {
        if (!valid() || frames!=int(r.frames.size())) return false;
        History next(limit);
        try {
            for (int i=0;i<frames;++i)
                next.append(r.frames[i].seconds,row(Curvature,i),size_t(count));
        } catch (const std::invalid_argument&) {return false;}
        h=next;
        return true;
    }
};

inline View read(const RigidResult& r,int id) {
    if (id<0 || r.frames.empty() || r.frames.size()>size_t(std::numeric_limits<int>::max())) return {};
    View v;
    v.frames=int(r.frames.size());
    for (const auto& c:r.channels) {
        if (c.sourceId!=id) continue;
        if (c.sourceType=="flexibleCables" && c.variable=="MinBendLimit") {
            if (v.limit || c.components!=1 || c.unit!="mm" || c.values.size()!=r.frames.size() ||
                !std::isfinite(c.values.front()) || c.values.front()<=0. ||
                !std::all_of(c.values.begin(),c.values.end(),[&](double d){return d==c.values.front();})) return {};
            v.limit=c.values.front();
        }
        if (!matrix(c)) continue;
        for (int k=0;k<Columns;++k) {
            const auto& d=description(k);
            if (c.variable!=QLatin1String(d.key)) continue;
            if (v.table[k] || c.unit!=QString::fromUtf8(d.unit) || c.components<=0 ||
                (v.count && v.count!=c.components) || c.values.size()!=r.frames.size()*size_t(c.components)) return {};
            v.table[k]=&c;
            v.count=c.components;
            break;
        }
    }
    for (int k=Start;k<=Bending;++k) if (!v.table[k]) return {};
    v.id=id;
    return v;
}

// 只在切换结果或打开分析时完整校验。相邻单元共用显示截面，显示其不利侧，导出仍逐单元原样保存。
inline bool validate(const View& v,const RigidResult& r) {
    if (!v.valid() || v.frames!=int(r.frames.size())) return false;
    for (const auto* c:v.table) if (c)
        for (double d:c->values) if (!std::isfinite(d)) return false;
    for (int f=0;f<v.frames;++f) {
        if (!std::isfinite(r.frames[f].seconds) || (f && r.frames[f].seconds<=r.frames[f-1].seconds)) return false;
        double end=0.;
        for (int j=0;j<v.count;++j) {
            const double begin=v.get(Start,f,j);
            if (std::abs(end-begin)>1.e-7) return false;
            end=v.get(End,f,j);
            const double station=v.get(Station,f,j);
            if (end<begin || station<begin-1.e-7 || station>end+1.e-7 || v.get(Curvature,f,j)<0. ||
                v.get(MinAxial,f,j)>v.get(MaxAxial,f,j) || v.get(Bending,f,j)<0. ||
                (v.table[Torsion] && v.get(Torsion,f,j)<0.) || (v.table[Stress] && v.get(Stress,f,j)<0.)) return false;
        }
    }
    return true;
}

inline Contour buildContour(const RigidResult& r,int body,int vertices,int frames) {
    if (body>-10000 || body<=-20000 || vertices<=2 || frames!=int(r.frames.size())) return {};
    const auto view=read(r,-10000-body);
    if (!view.valid() || view.count>=vertices || (vertices-2)%(view.count+1)) return {};
    const int sides=(vertices-2)/(view.count+1);
    if ((sides!=4 && sides!=8 && sides!=16) || !validate(view,r)) return {};
    Contour c;
    c.limit=view.limit;
    c.samples=frames;
    c.elements=view.count;
    c.sides=sides;
    c.curvature=view.table[Curvature]->values;
    c.moment=view.table[Bending]->values;
    if (view.table[Torsion]) c.torsion=view.table[Torsion]->values;
    // 老归档仍支持曲率和内力。缺少完整物性与两端材料量时不生成正应变或正应力。
    MaterialView material;
    if (material.bind(r,view.id).isEmpty() && material.count==view.count) {
        std::vector<double> values;
        values.reserve(c.curvature.size());
        const double E=material.section.youngModulusMPa;
        try {
            for (int i=0;i<frames;++i) {
                for (int j=0;j<view.count;++j) {
                    const double a=motion::fea::cableMaxAbsNormalStrain(material.section,material.at(i,j));
                    if (!std::isfinite(a*100.) || !std::isfinite(a*E)) return c;
                    values.push_back(a);
                }
            }
        } catch (const std::invalid_argument&) {return c;}
        c.normalStrain=std::move(values);
        c.modulusMPa=E;
    }
    return c;
}

inline bool exportCsv(const RigidResult& result,int id,const QString& path,QString& error) {
    error.clear();
    const auto v=read(result,id);
    if (!validate(v,result)) {error="缺少完整的线缆分段结果，请重新求解。";return false;}
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {error=file.errorString();return false;}
    QByteArray bytes("\xEF\xBB\xBF",3);
    bytes+="线缆编号,帧,时间(s),单元,起点弧长(mm),终点弧长(mm),弯曲峰值弧长(mm),峰值X(mm),峰值Y(mm),峰值Z(mm),"
           "峰值曲率(1/mm),最小弯曲半径(mm),半径下限(mm),弯曲利用率(%),超限,最小轴力(N),最大轴力(N),弯矩(N·mm),扭矩(N·mm),等效应力(MPa)\r\n";
    auto flush=[&]{
        if (file.write(bytes)!=bytes.size()) {error=file.errorString();file.cancelWriting();return false;}
        bytes.clear();
        return true;
    };
    const History h(v.limit);
    const auto cell=[&](double x){bytes+=',';bytes+=QByteArray::number(x,'g',16);};
    for (int f=0;f<v.frames;++f) {
        for (int j=0;j<v.count;++j) {
            bytes+=QByteArray::number(id);
            bytes+=',';bytes+=QByteArray::number(f+1);
            cell(result.frames[f].seconds);
            bytes+=',';bytes+=QByteArray::number(j+1);
            for (int k=Start;k<=Curvature;++k) cell(v.get(Column(k),f,j));
            const double kappa=v.get(Curvature,f,j);
            if (kappa>1.e-12) cell(1./kappa); else bytes+=',';
            if (h.hasLimit()) {
                cell(v.limit);
                cell(v.value(Quantity::Utilization,f,j));
                bytes+=h.exceeds(kappa)?",1":",0";
            } else bytes+=",,,";
            for (int k=MinAxial;k<Columns;++k) {
                if (v.table[k]) cell(v.get(Column(k),f,j)); else bytes+=',';
            }
            bytes+="\r\n";
            if (bytes.size()>65536 && !flush()) return false;
        }
    }
    if (!flush()) return false;
    if (file.commit()) return true;
    error=file.errorString();
    return false;
}

} // namespace MotionOcc::CableField
