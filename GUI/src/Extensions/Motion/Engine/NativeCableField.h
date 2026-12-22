#pragma once
#pragma execution_character_set("utf-8")

#include "RigidMotion.h"
#include "motion/fea/CableOutput.h"

#include <array>
#include <limits>
#include <stdexcept>
#include <vector>

namespace MotionOcc {

// 单元矩阵沿用结果文件的逐帧多分量通道。分量按材料从首端到尾端排列，不能按 XYZ 解释。
namespace CableField {
enum Column { Start, End, Station, X, Y, Z, Curvature, MinAxial, MaxAxial, Bending, Torsion, Stress, Columns };
struct Description { const char* key; const char* unit; };

inline const Description& description(int column) {
    static const Description data[Columns]={
        {"ArcStart","mm"},{"ArcEnd","mm"},{"LocalBendStation","mm"},{"BendX","mm"},{"BendY","mm"},{"BendZ","mm"},
        {"SegmentCurvature","1/mm"},{"MinAxialForce","N"},{"MaxAxialForce","N"},{"BendingMoment","N·mm"},
        {"TorsionalMoment","N·mm"},{"EquivalentStress","MPa"}
    };
    return data[column];
}

inline bool matrix(const ResultChannel& channel) { return channel.sourceType==QLatin1String("cableSegments"); }

struct Writer {
    std::array<ResultChannel,Columns> table;
    std::array<ResultChannel,3> nodes;
    int count;

    Writer(int id,const motion::fea::CableLineOutput& initial) : count(int(initial.segments.size())) {
        if (count<=0) throw std::invalid_argument("缺少线缆单元。");
        for (int k=0;k<3;++k)
            nodes[k]={QStringLiteral("cableNodes"),id,QStringLiteral("Node")+QStringLiteral("XYZ").mid(k,1),
                      QStringLiteral("mm"),count+1,{}};
        for (int k=0;k<Columns;++k) {
            if ((k==Stress && !initial.hasStress) || (k==Torsion && !initial.hasTorsion)) continue;
            const auto& d=description(k);
            table[k]={QStringLiteral("cableSegments"),id,QString::fromLatin1(d.key),QString::fromUtf8(d.unit),count,{}};
        }
    }

    void append(const motion::fea::CableLineOutput& frame) {
        if (int(frame.segments.size())!=count)
            throw std::runtime_error("线缆单元数与首帧不一致。");
        if (int(frame.nodePositionsMm.size())!=count+1)
            throw std::runtime_error("线缆求解节点数与单元数不一致。");
        for (const auto& p:frame.nodePositionsMm)
            for (int k=0;k<3;++k) nodes[k].values.push_back(p[k]);
        for (const auto& e:frame.segments) {
            const double values[Columns]={e.startMm,e.endMm,e.bendStationMm,
                e.bendPointMm[0],e.bendPointMm[1],e.bendPointMm[2],e.curvaturePerMm,
                e.minAxialN,e.maxAxialN,e.bendingNmm,e.torsionNmm,e.stressMPa};
            for (int k=0;k<Columns;++k)
                if (!table[k].sourceType.isEmpty()) table[k].values.push_back(values[k]);
        }
    }
    void commit(RigidResult& result) {
        for (auto& channel:nodes) result.channels.push_back(std::move(channel));
        for (auto& channel:table)
            if (!channel.sourceType.isEmpty()) result.channels.push_back(std::move(channel));
    }
};
} // namespace CableField
} // namespace MotionOcc
