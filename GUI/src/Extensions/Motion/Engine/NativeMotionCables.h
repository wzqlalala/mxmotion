#pragma once
#pragma execution_character_set("utf-8")

#include "NativeMotionGeometry.h"
#include "motion/core/Vector.h"
#include "motion/physics/Load.h"
#include "motion/fea/CableSection.h"
#include "motion/fea/CableOutput.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <array>
#include <map>
#include <memory>
#include <vector>

namespace motion {
class MotionBody;
class MotionLinkMateGeneric;
namespace fea {
class MotionCableLine;
class CableFlexibleContact;
struct CableLineState;
class MotionMesh;
class MotionLinkPointFrame;
class MotionLinkDirFrame;
class MotionNodeFEAxyzrot;
class MotionNodeFEAxyzD;
class MotionElementBeamEuler;
class MotionElementCableANCF;
} // namespace fea
} // namespace motion

namespace MotionOcc {

class NativeMotionSystem;
struct RigidResult;

inline constexpr int kCableTubeSides = 16;

struct NativeCableSectionProps : motion::fea::CableSection {
    QString sectionMode = QStringLiteral("Circular");
};

struct NativeCablePolylineSample {
    std::vector<motion::MotionVector<>> centerlinePoints;
    std::vector<double> arcPositionsMm;
    std::vector<double> pointStressMPa;
    double tubeRadiusMm = 4.0;
    std::vector<double> referenceNodes;
    std::vector<int> surfaceTriangles;
    std::vector<double> vertexPositions;
    std::vector<double> vertexStressMPa;
};

NativeCableSectionProps computeCableSectionProps(const QJsonObject& definition);

std::vector<motion::MotionVector<>> buildCableInitialPolyline(const QJsonObject& definition,
                                                              int sampleCount,
                                                              double* outArcLengthMm = nullptr);

void buildCablePreviewTubeMesh(const std::vector<motion::MotionVector<>>& points,
                               double radiusMm,
                               const std::vector<double>& pointScalars,
                               NativeCablePolylineSample& outMesh,
                               bool buildTopology);

// 预览与求解使用相同的节点、截面尺寸和初始宽度方向。
QString cableAnalysisIssue(const QJsonObject& definition);
bool buildCableSectionPreview(const QJsonObject& definition, NativeCablePolylineSample& sample);

QString pulleyPathIssue(const QJsonObject& definition);

void buildPulleyPreviewPolyline(const QJsonObject& definition,
                                std::vector<motion::MotionVector<>>& outPoints,
                                double* outTotalLengthMm = nullptr);

double resolveTensionCableFreeLength(const QJsonObject& definition,
                                     const motion::MotionVector<>& worldI,
                                     const motion::MotionVector<>& worldJ,
                                     double stiffnessNmm);

void resolveCableBodyOverrides(const NativeMotionDocument& doc,
                               const std::function<std::string(int, const motion::MotionVector<>&)>& makeHubFn,
                               std::map<QString, std::string>& outOverrides);

// 按路径次序分配夹点，在构造求解系统前给出可定位的错误。
QString cableRouteIssue(const QJsonObject& definition);

namespace Harness { struct Runtime; struct Frame; }
struct NativeFlexibleCableFrameRecord : motion::fea::CableLineOutput {
    std::shared_ptr<const Harness::Frame> harness;
    std::vector<double> vertexPositions;
    std::vector<double> vertexStressMPa;
};

struct NativeFlexibleCableRuntime {
    int id = -1;
    QString name;
    double bendLimitMm = 0.;
    double inspectionDiameterMm = 0.;
    std::shared_ptr<motion::fea::MotionCableLine> line;
    std::shared_ptr<motion::fea::CableFlexibleContact> flexibleContact;
    std::shared_ptr<Harness::Runtime> harness;
    std::shared_ptr<const motion::fea::CableLineState> equilibriumStart;
    double installedLengthMm = 0.;
    std::vector<double> referenceNodes;
    std::vector<int> surfaceTriangles;
    std::vector<NativeFlexibleCableFrameRecord> history;
};

struct NativePulleyCableFrameRecord {
    double timeS = 0.0;
    double maxTensionN = 0.0;
    double minTensionN = 0.0;
    double totalLengthMm = 0.0;
    double extensionMm = 0.0;
    // 首锚、尾锚、各轮心在当前接受帧的全局坐标。
    std::vector<std::array<double,3>> mountPointsMm;
    std::array<double, 3> anchorForceIN{0.0, 0.0, 0.0};
    std::array<double, 3> anchorForceJN{0.0, 0.0, 0.0};
    std::vector<std::array<double, 3>> pulleyReactionsN;
    std::vector<std::array<double, 3>> pulleyMomentsNmm;
    std::vector<double> entryRad;
    std::vector<double> exitRad;
    double lengthRateMmS = 0.;
    double elasticEnergyJ = 0.;
    double dampingLossW = 0.;
    double payoutMm=0., payoutRateMmS=0., winchPowerW=0.;
    std::vector<double> spanTensionN;
    std::vector<double> slipMmS;
    std::vector<double> wrapRad;
    std::vector<bool> lifted;
    std::vector<double> vertexPositions;
    std::vector<double> vertexStressMPa;
};

struct NativePulleyCableLoad;

struct NativePulleyCableRuntime {
    int id = -1;
    QString name;
    double radiusMm = 2.0;
    double areaMm2 = 12.566;
    std::shared_ptr<NativePulleyCableLoad> load;
    std::vector<double> referenceNodes;
    std::vector<int> surfaceTriangles;
    std::vector<NativePulleyCableFrameRecord> history;
};

struct NativeCableRuntimeSet {
    std::vector<NativeFlexibleCableRuntime> flexibleCables;
    std::vector<NativePulleyCableRuntime> pulleyCables;
    bool empty() const { return flexibleCables.empty() && pulleyCables.empty(); }
};

void checkNativeCableStarts(const NativeMotionSystem& system);

void buildNativeCables(NativeMotionSystem& system,
                       const NativeMotionInput& input,
                       const std::map<QString, std::string>& bodyOverrides,
                       const std::function<bool()>& stopRequested = {});

void sampleNativeCables(NativeMotionSystem& system, double time);

std::vector<std::size_t> captureNativeCableFrameCounts(const NativeMotionSystem& system);
void restoreNativeCableFrameCounts(NativeMotionSystem& system, const std::vector<std::size_t>& counts);

void appendNativeCableResults(const NativeMotionSystem& system, RigidResult& result);

} // namespace MotionOcc
