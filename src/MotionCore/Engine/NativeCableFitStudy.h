#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableEquilibrium.h"
#include <QSaveFile>

namespace MotionOcc::CableFit {
enum class Goal { Force, Bend, Shortest };
struct Input {
    QJsonObject row;
    CableRoute::Vec gravity{};
    CableRoute::Limits limits;
    int scenarioId=-1;
    int control=-1; // 端点和路径点共用面板中的顺序
    int axis=0;
    Goal goal=Goal::Force;
    double lengthRangeMm=0.,positionRangeMm=0.,lengthToleranceMm=0.,positionToleranceMm=0.;
    double forceLimitN=0.;
};

struct Sample {
    double lengthErrorMm=0.,positionErrorMm=0.,forceN=0.,displacementMm=0.;
    int criticalNode=-1;
    bool passed=false;
    QString issue;
    CableRoute::Review loaded;
    std::shared_ptr<const NativeCablePolylineSample> shape;
};

struct Design {
    QJsonObject nominal;
    double lengthMm=0.,shiftMm=0.,worstForceN=0.,worstCurvature=0.,smallestGapMm=0.;
    CableRoute::Review installed;
    int passed=0;
    bool feasible=false;
    std::vector<Sample> samples;
};

struct Report {
    QString issue;
    bool cancelled=false;
    int recommended=-1;
    std::vector<Design> designs;
    QByteArray csv;
    bool complete() const {return !cancelled && issue.isEmpty() && !designs.empty() && !csv.isEmpty();}
    bool save(const QString& path,QString& error) const {
        if (!complete()) {error=QStringLiteral("没有完整的安装计算结果。");return false;}
        QSaveFile output(path);
        if (!output.open(QIODevice::WriteOnly) || output.write(csv)!=csv.size() || !output.commit()) {
            error=output.errorString();return false;
        }
        error.clear();return true;
    }
};

// 只包含一个名义设计的离散工况。视口、STL 和节点表取自同一次计算。
struct Envelope {
    int designIndex=-1;
    double cellMm=0.,nominalMm3=0.,volumeMm3=0.;
    bool rectangular=false,cancelled=false;
    std::shared_ptr<const NativeCablePolylineSample> shape;
    QByteArray surface,nodes;
    QString issue;
    bool complete() const {
        return !cancelled && issue.isEmpty() && shape && !surface.isEmpty() && !nodes.isEmpty();
    }
    bool save(const QString& path,bool asNodes,QString& error) const {
        if (!complete()) {error=QStringLiteral("公差包络尚未生成。");return false;}
        const auto& data=asNodes?nodes:surface;
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data)!=data.size() || !f.commit()) {
            error=f.errorString();return false;
        }
        error.clear();return true;
    }
};

MX_EXT_MOTION_EXPORT Envelope envelope(const Input& in,const Design& design,int index,const std::atomic_bool* stop);
MX_EXT_MOTION_EXPORT int sampleCount(const Input& input);
MX_EXT_MOTION_EXPORT Report run(const Input& input,const CableRoute::Space* space,
                 const std::atomic_bool* stop,std::atomic<int>* progress);
} // namespace MotionOcc::CableFit
