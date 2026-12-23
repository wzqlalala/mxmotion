#pragma once

#include "NativeMotionGeometry.h"
#include "NativeMotionActuators.h"
#include "NativeMotionCables.h"
#include "motion/physics/SystemSMC.h"
#include "motion/physics/ConstraintProjection.h"
#include "motion/physics/LinkMotor.h"
#include "motion/functions/Function_Setpoint.h"
#include "motion/modal/FlexBodyBuilder.h"

#include <functional>
#include <cstdint>
#include <memory>
#include <set>

namespace motion { class MotionFlexBodyAuxRef; }

namespace motion { namespace flex_contact { class Surface; } }

namespace MotionOcc {

// The native engine records a completed dynamics step before checking its
// geometric boundaries. The adapter uses its pre-record end-of-step hook to
// reject that trial state without recording it as an accepted result.
struct NativeGeometryBoundary {
    QString jointId;
    QString kind;
    double attemptedTime = 0;
    double distanceMm = 0;
};
constexpr double NativeGeometryBoundaryToleranceMm = 0.03;

// A rejected trial state. It is thrown before the engine records a frame, so
// rigid channels, flexible meshes and modal coordinates retain one time axis.
struct NativeFlexDivergence {
    int flexId = -1;
    double attemptedTime = 0;
    QString reason;
};

struct NativePidSample { double time, target, feedback, error, output; };
struct NativePidRuntime {
    int id=-1;
    int driveId=-1;
    QJsonObject definition;
    QJsonObject trajectory;
    QJsonObject sensor;
    std::function<double(double)> sensorValue;
    std::shared_ptr<motion::MotionFunction> targetFunction;
    double targetScale=1., feedbackScale=1.;
    std::shared_ptr<motion::MotionLinkMotor> motor;
    std::shared_ptr<motion::MotionFunction_Setpoint> setpoint;
    std::shared_ptr<NativeEffortRuntime> effort;
    QString feedbackUnit,outputUnit;
    double integral=0, lastFeedback=0, lastTime=0, unwrappedAngle=0;
    bool hasSample=false, hasAngle=false;
    std::vector<NativePidSample> history;
};

class NativeMotionSystem : public motion::MotionSystemSMC {
public:
    std::vector<NativePidRuntime> controllers;
    // 历史输入只允许在结果帧完整记录后提交，迭代和回退时只读。
    std::vector<std::function<void(double)>> acceptMeasurements;
    double lastMeasurementTime=-1.;
    std::map<int, std::shared_ptr<motion::MotionBody>> nativeBodies;
    std::map<int, std::shared_ptr<motion::MotionLinkMotor>> nativeMotors;
    std::map<int, std::shared_ptr<NativeEffortRuntime>> effortMotors;
    std::map<int, std::shared_ptr<NativeHydraulicRuntime>> hydraulicCylinders;
    std::map<int, std::shared_ptr<NativeHydraulicMotorRuntime>> hydraulicMotors;
    std::shared_ptr<NativeHydraulicCircuitRuntime> hydraulicCircuit;
    std::map<int, std::shared_ptr<NativeElectricMotorRuntime>> electricMotors;
    std::map<int, std::shared_ptr<NativeEhaRuntime>> ehaActuators;
    std::map<int, std::shared_ptr<NativeEmaRuntime>> emaActuators;
    std::shared_ptr<NativeElectricDriveRuntime> electricDrive;
    bool hasNativeHydraulics() const {
        return !hydraulicCylinders.empty() || !hydraulicMotors.empty() || hydraulicCircuit != nullptr
            || !electricMotors.empty() || !ehaActuators.empty() || !emaActuators.empty() || electricDrive != nullptr;
    }
    std::map<std::string, std::shared_ptr<motion::MotionLinkBase>> nativeJoints;
    std::set<int> importedMnfBodyIds;
    std::map<int,std::shared_ptr<motion::flex_contact::Surface>> flexibleSurfaces;
    NativeCableRuntimeSet cables;
    bool hasNativeFlexibleCables = false;
    double acceptedStepSize=0, acceptedEndTime=0;
    double scheduledFrameTime=-1.; // 事件加密帧，未启用时维持旧方案的等间隔时间轴
    std::uint64_t acceptedStepIndex=0;
    const NativeMotionInput* sourceInput=nullptr;
    bool projectPositions=false;
    bool inInternalSubstep=false;
    bool weightIndependentFlexProjectionWithStiffness=false;
    bool allowFullRankPositionProjection=false;
    bool usedFullRankPositionProjection=false;
    bool usedBilateralProjectionSolver=false;
    std::function<void(double)> validateFlexState;
    std::function<void(double)> captureFlexState;
    std::map<QString, std::shared_ptr<motion::MotionFunction_Setpoint>> cosimSetpoints;
    std::function<void(NativeMotionSystem&, double)> onAcceptedStepCosim;
    int positionIterations=50;
    std::vector<motion::modal::MotionModalAssembly*> rigidInterfaceFlex;
    void configureControllers(const NativeMotionInput& input);
    void prepareStaticDescriptor(){DescriptorPrepareInject(*GetSystemDescriptor());}
    void runSetupInitial(){SetupInitial();}
    void markAccelerationReadyForRecord(){initial_acceleration_status = InitialAccelerationStatus::READY;}
    void projectConstraintVelocity(motion::MotionState& position, motion::MotionStateDelta& velocity, double& time);
    void projectAcceptedPositions(bool timeAdjusted);
    void CustomEndOfStep() override;

private:
    motion::MotionConstraintProjectionOptions buildConstraintProjectionOptions() const;
    motion::MotionConstraintProjection m_constraintProjection;
    friend void validateNativeAcceptedConstraints(const NativeMotionSystem& system);
    struct AcceptedConstraintValidation;
    mutable std::shared_ptr<const AcceptedConstraintValidation> m_acceptedConstraintValidation;
};

std::shared_ptr<motion::MotionSolver> makeNativeEquilibratedQr(const NativeMotionSystem* sys = nullptr);
void validateNativeAcceptedConstraints(const NativeMotionSystem& system);
void rejectNativeGeometryBoundary(const NativeMotionSystem& system);

struct NativeFlexRuntime {
    int id=-1, bodyId=-1;
    motion::modal::MotionFlexBodyResult result;
    std::shared_ptr<motion::MotionFlexBodyAuxRef> importedBody;
    bool hasImportedTopology = false;
    std::vector<int> importedNodeIds;
    std::vector<int> importedBoundNodeIds;
    motion::MotionFrame<> importedReferencePose;
    std::vector<double> times;
    std::vector<std::vector<double>> modalCoordinates;
    std::vector<std::vector<double>> nodePositions;
    std::vector<int> tetrahedra;
    double densityKgMm3=0;
    std::vector<std::vector<double>> interfacePoses;
    std::vector<double> referenceInterfacePoses;
    bool reducedDynamics=true;
    FlexModalBasis modalBasis;
};

NativeFlexRuntime buildImportedMnfFlex(NativeMotionSystem& system, const PreparedBody& body,
                                       const QJsonObject& definition, const QString& path,
                                       const motion::MotionFrame<>& referencePose,
                                       const motion::MotionVector<>& initialVelocity,
                                       const motion::MotionVector<>& initialAngularVelocity,
                                       const std::set<int>& extraBoundNodeIds = {});
std::vector<NativeFlexRuntime> buildNativeFlex(NativeMotionSystem& system, const NativeMotionInput& input,
                                             const SolverCallbacks& callbacks, bool inspectionOnly=false);
void captureNativeFlex(std::vector<NativeFlexRuntime>& flex, double time);
void validateNativeFlex(const std::vector<NativeFlexRuntime>& flex, double time);
void extractNativeResults(const NativeMotionInput& input, const NativeMotionSystem& system,
                          const std::vector<NativeFlexRuntime>& flex, RigidResult& result,
                          size_t acceptedCount,std::vector<ResultChannel>& observations);

// Sensor data is evaluated from the same accepted body state for runtime PID
// and post-processing; components are XYZ or a scalar value in element zero.
std::vector<double> evaluateNativeSensor(const QJsonObject& definition,
                                       const std::map<int,motion::state_kinematic>& bodies,
                                       const std::map<int,motion::joint_result>& joints = {},
                                       const std::map<int,motion::motion_result>& drives = {});

} // namespace MotionOcc
