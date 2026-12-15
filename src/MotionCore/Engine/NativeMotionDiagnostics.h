#pragma once

#include "NativeMotionDocument.h"
#include "NativeMotionSolver.h"

#include <QString>
#include <QVector>
#include <functional>

namespace MotionOcc {

struct MotionDiagnosticItem {
    enum class Severity { Pass, Warning, Error } severity = Severity::Pass;
    QString category;
    QString collection;
    int entityId = -1;
    QString entityName;
    QString message;
};

struct MotionDiagnosticReport {
    int totalBodies = 0;
    int movingBodies = 0;
    int fixedBodies = 0;
    int flexBodies = 0;
    int activeJoints = 0;
    int activeDrives = 0;
    int activeForces = 0;

    int hydraulicActuators = 0;
    int hydraulicNodes = 0;
    int hydraulicComponents = 0;
    int electricActuators = 0;
    int electricPowerDevices = 0;

    bool hasJacobianAnalysis = false;
    int velocityDofs = 0;
    int constraintEquations = 0;
    int jacobianRank = 0;
    int topologicalDofs = 0;
    int effectiveDofs = 0;
    int redundantEquations = 0;
    double maxInitialViolation = 0.0;

    int errorCount = 0;
    int warningCount = 0;
    QVector<MotionDiagnosticItem> items;
};

using PrepareDiagnosticInputFn = std::function<bool(int scenarioId, NativeMotionInput& outInput, QString& outError)>;

MotionDiagnosticReport diagnoseNativeMotion(const NativeMotionDocument& document,
                                            int scenarioId = -1,
                                            const PrepareDiagnosticInputFn& prepareInput = {});

} // namespace MotionOcc
