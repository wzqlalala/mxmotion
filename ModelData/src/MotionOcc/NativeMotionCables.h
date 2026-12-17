#pragma once
#pragma execution_character_set("utf-8")

#include "NativeMotionGeometry.h"
#include "motion/core/Vector.h"
#include "motion/physics/Load.h"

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
class MotionMesh;
class MotionNodeFEAxyzrot;
class MotionNodeFEAxyzD;
class MotionElementBeamEuler;
class MotionElementCableANCF;
class MotionContactSurfaceNodeCloud;
} // namespace fea
} // namespace motion

namespace MotionOcc {

class NativeMotionSystem;
struct RigidResult;

struct NativeCableSectionProps {
    QString sectionMode = QStringLiteral("Circular");
    double outerRadiusMm = 4.0;
    double visualRadiusMm = 4.0;
    double areaMm2 = 50.265;
    double iyyMm4 = 201.06;
    double izzMm4 = 201.06;
    double jMm4 = 402.12;
    double widthYMm = 8.0;
    double thicknessZMm = 4.0;
    double youngModulusMPa = 2000.0;
    double shearModulusMPa = 769.23;
    double densityKgM3 = 1800.0;
    double EA_N = 100531.0;
    double EIy_Nmm2 = 402124.0;
    double EIz_Nmm2 = 402124.0;
    double GJ_Nmm2 = 309326.0;
    double massPerLengthKgM = 0.090477;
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

struct NativeCableEndpointBinding {
    std::shared_ptr<motion::MotionBody> body;
    motion::MotionVector<> localPoint;
    int nodeIndex = 0;
    QString clampMode = QStringLiteral("Clamped");
    std::shared_ptr<motion::MotionLinkMateGeneric> mateLink;
};

struct NativeFlexibleCableFrameRecord {
    double time = 0.0;
    double maxTensionN = 0.0;
    double minTensionN = 0.0;
    double maxBendingMomentNmm = 0.0;
    double maxEquivalentStressMPa = 0.0;
    double endTensionIN = 0.0;
    double endTensionJN = 0.0;
    std::array<double, 3> clampForceIN{0.0, 0.0, 0.0};
    std::array<double, 3> clampTorqueINmm{0.0, 0.0, 0.0};
    std::array<double, 3> clampForceJN{0.0, 0.0, 0.0};
    std::array<double, 3> clampTorqueJNmm{0.0, 0.0, 0.0};
    std::vector<double> vertexPositions;
    std::vector<double> vertexStressMPa;
};

struct NativeFlexibleCableRuntime {
    int id = -1;
    QString name;
    bool useAncf = false;
    NativeCableSectionProps props;
    std::shared_ptr<motion::fea::MotionMesh> mesh;
    std::vector<std::shared_ptr<motion::fea::MotionNodeFEAxyzrot>> eulerNodes;
    std::vector<std::shared_ptr<motion::fea::MotionElementBeamEuler>> eulerElems;
    std::vector<std::shared_ptr<motion::fea::MotionNodeFEAxyzD>> ancfNodes;
    std::vector<std::shared_ptr<motion::fea::MotionElementCableANCF>> ancfElems;
    std::vector<NativeCableEndpointBinding> bindings;
    std::shared_ptr<motion::fea::MotionContactSurfaceNodeCloud> contactCloud;
    std::vector<double> referenceNodes;
    std::vector<int> surfaceTriangles;
    std::vector<NativeFlexibleCableFrameRecord> history;
};

struct NativePulleyCableFrameRecord {
    double time = 0.0;
    double maxTensionN = 0.0;
    double minTensionN = 0.0;
    double totalLengthMm = 0.0;
    double extensionMm = 0.0;
    std::array<double, 3> anchorForceIN{0.0, 0.0, 0.0};
    std::array<double, 3> anchorForceJN{0.0, 0.0, 0.0};
    std::vector<std::array<double, 3>> pulleyReactionsN;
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

void buildNativeCables(NativeMotionSystem& system,
                       const NativeMotionInput& input,
                       const std::map<QString, std::string>& bodyOverrides);

void sampleNativeCables(NativeMotionSystem& system, double time);

std::vector<std::size_t> captureNativeCableFrameCounts(const NativeMotionSystem& system);
void restoreNativeCableFrameCounts(NativeMotionSystem& system, const std::vector<std::size_t>& counts);

void appendNativeCableResults(const NativeMotionSystem& system, RigidResult& result);

} // namespace MotionOcc
