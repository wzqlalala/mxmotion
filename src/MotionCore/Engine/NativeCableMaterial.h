#pragma once
#pragma execution_character_set("utf-8")
#include "NativeCableField.h"
#include "motion/fea/CableSection.h"

namespace MotionOcc::CableField {

// 固定材料位置取两侧极限。即使夹点的空间坐标相同，相邻单元输出也不可混合。
enum MaterialColumn { EpsI,EpsJ,KyI,KyJ,KzI,KzJ,Young,Radius,Width,Thickness,MaterialColumns };
inline const Description& materialDescription(int c) {
    static const Description data[MaterialColumns]={
        {"AxialStrainI","1"},{"AxialStrainJ","1"},{"BendYI","1/mm"},{"BendYJ","1/mm"},
        {"BendZI","1/mm"},{"BendZJ","1/mm"},{"SectionE","MPa"},{"SectionRadius","mm"},
        {"SectionWidth","mm"},{"SectionThickness","mm"}};
    return data[c];
}

struct MaterialWriter {
    std::array<ResultChannel,MaterialColumns> table;
    std::array<double,4> properties{};
    int count=0;
    MaterialWriter(int id,const motion::fea::CableLineOutput& first,const motion::fea::CableSection& section) {
        if (!first.hasTorsion || !first.hasStress) return;
        const bool rect=section.kind==motion::fea::CableSectionKind::Rectangular;
        properties={section.youngModulusMPa,rect?0.:section.outerRadiusMm,
                    rect?section.widthYMm:0.,rect?section.thicknessZMm:0.};
        count=int(first.segments.size());
        for (int k=0;k<MaterialColumns;++k) {
            const auto& d=materialDescription(k);
            table[k]={QStringLiteral("cableSegments"),id,QString::fromLatin1(d.key),QString::fromUtf8(d.unit),
                      k<Young?count:1,{}};
        }
    }
    void append(const motion::fea::CableLineOutput& r) {
        if (!count) return;
        if (!r.hasStress || !r.hasTorsion || int(r.segments.size())!=count)
            throw std::runtime_error("线缆材料位置或截面已改变。");
        for (const auto& e:r.segments) {
            const double v[Young]={e.axialStrain[0],e.axialStrain[1],e.bendYPerMm[0],e.bendYPerMm[1],
                                   e.bendZPerMm[0],e.bendZPerMm[1]};
            for (int k=0;k<Young;++k) table[k].values.push_back(v[k]);
        }
        for (int k=Young;k<MaterialColumns;++k) table[k].values.push_back(properties[k-Young]);
    }
    void commit(RigidResult& result) {
        if (count) for (auto& channel:table) result.channels.push_back(std::move(channel));
    }
};

// 全部截面量来自该次求解，重开归档时不读取当前模型材质。
struct MaterialView {
    std::array<const ResultChannel*,MaterialColumns> values{};
    int count=0;
    motion::fea::CableSection section{};
    QString bind(const RigidResult& result,int id) {
        *this=MaterialView{};
        if (id<0 || result.frames.size()<2) return "请先完成至少两帧的线缆求解。";
        bool physical=false,torsion=false;
        for (const auto& ch:result.channels) {
            if (ch.sourceId!=id || !matrix(ch)) continue;
            if (ch.variable=="EquivalentStress") physical=true;
            if (ch.variable=="TorsionalMoment") torsion=true;
            for (int k=0;k<MaterialColumns;++k) {
                const auto& d=materialDescription(k);
                if (ch.variable!=QLatin1String(d.key)) continue;
                if (values[k] || ch.unit!=QString::fromUtf8(d.unit) || ch.components<1 ||
                    result.frames.size()>12000000u/std::size_t(ch.components) ||
                    (k<Young?(count && count!=ch.components):ch.components!=1) ||
                    ch.values.size()!=result.frames.size()*std::size_t(ch.components))
                    return "材料截面通道不完整或单位不符，请重新求解。";
                if (k<Young) count=ch.components;
                values[k]=&ch;
                break;
            }
        }
        if (!physical || !torsion) return "请选择具有圆形或矩形截面的共旋梁。";
        for (int k=0;k<MaterialColumns;++k) {
            if (!values[k]) return "本次结果没有固定截面的应变，请重新求解。";
            const auto& data=values[k]->values;
            for (double v:data)
                if (!std::isfinite(v) || (k>=Young && v!=data.front())) return "截面或应变时程无效。";
        }
        section.youngModulusMPa=values[Young]->values.front();
        section.outerRadiusMm=values[Radius]->values.front();
        section.widthYMm=values[Width]->values.front();
        section.thicknessZMm=values[Thickness]->values.front();
        if (!(section.youngModulusMPa>0.)) return "缺少截面弹性模量。";
        if (section.outerRadiusMm==0. && section.widthYMm>0. && section.thicknessZMm>0.)
            section.kind=motion::fea::CableSectionKind::Rectangular;
        else if (section.outerRadiusMm>0. && section.widthYMm==0. && section.thicknessZMm==0.)
            section.kind=motion::fea::CableSectionKind::Circular;
        else return "截面外形尺寸不一致。";
        return {};
    }
    motion::fea::CableSegmentOutput at(std::size_t i,int j) const {
        const auto pos=i*std::size_t(count)+std::size_t(j);
        motion::fea::CableSegmentOutput seg;
        for (int end=0;end<2;++end) {
            seg.axialStrain[end]=values[EpsI+end]->values[pos];
            seg.bendYPerMm[end]=values[KyI+end]->values[pos];
            seg.bendZPerMm[end]=values[KzI+end]->values[pos];
        }
        return seg;
    }
};
} // namespace MotionOcc::CableField
