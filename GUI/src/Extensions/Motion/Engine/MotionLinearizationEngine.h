#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "NativeMotionSolver.h"
#include "motion/core/Matrix.h"
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <complex>
#include <memory>
#include <vector>

namespace MotionOcc {

class NativeMotionSystem;
struct NativeFlexRuntime;

// Bundle of an instantiated solver runtime (implemented in NativeMotionSolver.cpp
// so linearization uses the exact same multibody/flex/1D assembly pipeline).
struct PreparedNativeRuntime {
    std::shared_ptr<NativeMotionInput> effectiveInput;
    std::shared_ptr<NativeMotionSystem> system;
    std::shared_ptr<std::vector<NativeFlexRuntime>> flex;
};

MX_EXT_MOTION_EXPORT bool instantiateNativeMotionRuntime(
    const NativeMotionInput& source,
    PreparedNativeRuntime& outRuntime,
    QString& error,
    const SolverCallbacks& callbacks = {});

enum class LinearizationOperatingPointMode {
    StaticEquilibrium = 0, // Solve static + 1D steady equilibrium at timeSec (default t = 0)
    SolvedFrame = 1,       // Reconstruct full pose, velocity & 1D states at frameIndex / timeSec of RigidResult
    InitialAssembled = 2   // Linearize directly around initial assembled state without static equilibration
};

enum class LinearizationChannelRole {
    ControlInput = 0,
    OutputChannel = 1
};

struct LinearizationChannelSpec {
    LinearizationChannelRole role = LinearizationChannelRole::ControlInput;
    QString key;          // Stable unique identifier, e.g. "inverters:1:Command"
    QString label;        // Concise UI label
    QString sourceType;   // Collection name: "inverters", "ehaActuators", "sensors", "joints", "bodies", ...
    int sourceId = -1;
    QString variable;     // "Command", "SensorValue", "Coordinate", "Rate", "Force", "BusVoltage", ...
    int component = 0;    // 0/1/2 for X/Y/Z, 3 for Magnitude, 0 for scalar
    QString unit;
    bool defaultSelected = false;
};

struct LinearizationConfig {
    LinearizationOperatingPointMode operatingPointMode = LinearizationOperatingPointMode::StaticEquilibrium;
    double operatingTimeSec = 0.0;
    int solvedFrameIndex = -1; // >= 0 selects exact frame in solvedResult; < 0 finds nearest to operatingTimeSec
    double positionPerturbation = 1.0e-6;
    double velocityPerturbation = 1.0e-5;
    double firstOrderPerturbation = 1.0e-5;
    double inputPerturbation = 1.0e-4;
    double jacobianSvdTolerance = 1.0e-8;
    double stabilityRealTolerance = 1.0e-5; // |Re(lambda)| <= tol => 临界
    bool collapseConjugatePairs = true;
    QVector<LinearizationChannelSpec> selectedInputs;
    QVector<LinearizationChannelSpec> selectedOutputs;
};

struct ModalEnergyComponent {
    QString componentName;       // e.g. "运动体1", "自动柔性体1", "弹簧1", "衬套1"
    QString category;            // "刚体" / "柔性体" / "弹簧阻尼" / "衬套" / "等效耦合场" / "机电液一阶"
    double kineticEnergyPct = 0.0;
    double strainEnergyPct = 0.0;
    double dampingEnergyPct = 0.0;
};

struct SystemEigenMode {
    int modeIndex = 0;
    bool isComplexPair = false;
    double realPart = 0.0;           // sigma [1/s]
    double imagPart = 0.0;           // |omega_d| [rad/s]
    double dampedFreqHz = 0.0;       // f_d = |omega_d| / (2*pi) [Hz]
    double undampedFreqHz = 0.0;     // f_n = |lambda| / (2*pi) [Hz]
    double dampingRatioPct = 0.0;    // zeta = -sigma / |lambda| * 100 [%]
    double timeConstantSec = 0.0;    // -1 / sigma [s] (0 if |sigma| ~ 0)
    int dominantStateIndex = -1;
    QString dominantStateName;
    double participationPct = 0.0;   // Scale-invariant participation [%]
    QString stabilityStatus;         // "稳定" / "临界" / "发散"

    QString dominantKineticComponent;
    double dominantKineticPct = 0.0;
    QString dominantStrainComponent;
    double dominantStrainPct = 0.0;
    QVector<ModalEnergyComponent> energyBreakdown;
};

struct LinearizedStateSpaceResult {
    bool valid = false;
    LinearizationOperatingPointMode operatingPointMode = LinearizationOperatingPointMode::StaticEquilibrium;
    double operatingTimeSec = 0.0;
    int solvedFrameIndex = -1;

    int totalVelocityDofs = 0;
    int mechanicalVelocityDofs = 0;
    int constraintEquations = 0;
    int constraintRank = 0;
    int independentMechanicalDofs = 0;
    int firstOrderStateCount = 0;
    int pidIntegralStateCount = 0;

    double equilibriumForceResidual = 0.0;
    double equilibriumConstraintResidual = 0.0;

    QStringList stateNames;
    QStringList stateUnits;
    Eigen::VectorXd operatingStateValues;

    QStringList inputKeys;
    QStringList inputNames;
    QStringList inputUnits;
    Eigen::VectorXd operatingInputValues;

    QStringList outputKeys;
    QStringList outputNames;
    QStringList outputUnits;
    Eigen::VectorXd operatingOutputValues;

    Eigen::MatrixXd A;
    Eigen::MatrixXd B;
    Eigen::MatrixXd C;
    Eigen::MatrixXd D;
    Eigen::MatrixXd constraintNullspaceBasis; // N in R^(nMech x nInd), C_q * N = 0, N^T * N = I

    std::vector<std::complex<double>> rawEigenvalues;
    QVector<SystemEigenMode> modes;
    QStringList diagnostics;

    MX_EXT_MOTION_EXPORT QJsonObject toJsonObject() const;
    MX_EXT_MOTION_EXPORT bool exportToCsv(const QString& filePath, QString& error) const;
    MX_EXT_MOTION_EXPORT bool exportToMatlabScript(const QString& filePath, QString& error) const;
    MX_EXT_MOTION_EXPORT bool exportToJson(const QString& filePath, QString& error) const;
};

struct FrequencyResponseConfig {
    double freqMinHz = 0.5;
    double freqMaxHz = 200.0;
    int numPoints = 240;
    bool logScale = true;
    bool adaptiveResonanceGrid = true;
    double excitationAmplitude = 1.0; // Steady-state harmonic input amplitude U0
};

struct FrequencyChannelMetrics {
    int inputIndex = 0;
    int outputIndex = 0;
    double dcGainLinear = 0.0;
    double dcGainDb = -160.0;
    double peakGainLinear = 0.0;
    double peakGainDb = -160.0;
    double peakPhaseDeg = 0.0;
    double peakFreqHz = 0.0;
    double peakForcedAmplitude = 0.0;
    double rmsGainLinear = 0.0;
    double isolationStartFreqHz = -1.0; // Lowest f > peakFreqHz above which |H(jw)| <= 1 (0 dB); -1 if none
};

struct FrequencyResponseResult {
    bool valid = false;
    QString operatingLabel;
    LinearizationOperatingPointMode operatingPointMode = LinearizationOperatingPointMode::StaticEquilibrium;
    double operatingTimeSec = 0.0;
    double excitationAmplitude = 1.0;

    QStringList inputKeys;
    QStringList inputNames;
    QStringList inputUnits;
    QStringList outputKeys;
    QStringList outputNames;
    QStringList outputUnits;

    std::vector<double> frequenciesHz;
    std::vector<Eigen::MatrixXcd> H; // H[k] is (ny x nu) transfer matrix at frequenciesHz[k]
    QVector<FrequencyChannelMetrics> channelMetrics;

    MX_EXT_MOTION_EXPORT const FrequencyChannelMetrics* findMetrics(int inputIdx, int outputIdx) const;
    MX_EXT_MOTION_EXPORT bool exportToCsv(const QString& filePath, QString& error) const;
};

class MX_EXT_MOTION_EXPORT MotionLinearizationEngine {
public:
    // Auto-discover available excitation inputs u and sensor/response outputs y from a document.
    static void discoverChannels(const NativeMotionDocument& document,
                                 QVector<LinearizationChannelSpec>& outInputs,
                                 QVector<LinearizationChannelSpec>& outOutputs);

    // Linearize at the configured operating point and compute (A, B, C, D), complex eigenmodes & modal energy distribution.
    static bool compute(const NativeMotionInput& input,
                        const LinearizationConfig& config,
                        LinearizedStateSpaceResult& outResult,
                        QString& error,
                        const RigidResult* solvedResult = nullptr,
                        const SolverCallbacks& callbacks = {});

    // Compute MIMO frequency-domain forced vibration / FRF H(j*2*pi*f) = C (j*w*I - A)^{-1} B + D from a linearized state-space model.
    static bool computeFrequencyResponse(const LinearizedStateSpaceResult& stateSpace,
                                         const FrequencyResponseConfig& config,
                                         FrequencyResponseResult& outFrf,
                                         QString& error);
};

} // namespace MotionOcc
