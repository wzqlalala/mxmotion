#pragma once

#include "NativeMotionSolver.h"

#include <QByteArray>
#include <QJsonObject>
#include <QStringList>

#include <array>
#include <map>

namespace MotionOcc {

struct DetectedContactPrimitive {
    enum class Kind { None, Sphere, Box };
    Kind kind = Kind::None;
    std::array<double, 3> localCenter{0.0, 0.0, 0.0};
    double radius = 0.0;
    std::array<double, 3> halfExtents{0.0, 0.0, 0.0};
    // Row-major 3x3 world-aligned basis [u0 | u1 | u2]: R(r, c) = localRot[3*r + c]
    std::array<double, 9> localRot{
        1.0, 0.0, 0.0,
        0.0, 1.0, 0.0,
        0.0, 0.0, 1.0};
    double minHalfThickness = 0.0;
};

struct NativeTriangleMesh {
    struct PartSubMesh {
        int partId = -1;
        std::vector<double> nodes;
        std::vector<int> triangles;
    };

    std::vector<double> nodes;
    std::vector<int> triangles;
    std::vector<int> boundaryEdges;
    std::vector<double> boundaryInward;
    DetectedContactPrimitive primitive;
    std::vector<PartSubMesh> subPartMeshes;
};

struct NativeCurveGeometry {
    std::vector<double> nodes;
    std::vector<double> samples; // p, unit tangent, curvature vector, ds/du
    bool closed = false;
};

struct NativeJointGeometry {
    NativeTriangleMesh surface;
    NativeCurveGeometry curveI;
    NativeCurveGeometry curveJ;
};

struct NativeFlexGeometry {
    int id = -1;
    int bodyId = -1;
    QJsonObject definition;
    double youngModulus = 0; // mN/mm^2
    double poissonRatio = 0;
    double density = 0; // kg/mm^3
    std::vector<double> nodes;
    std::vector<int> tetrahedra;
    std::vector<std::vector<int>> attachGroups;
    std::vector<double> attachPositions;
    // Independent mode is expanded only in the immutable prepared document.
    // Every patch then owns one real rigid port, joined by the full FEM mesh.
    bool independentInterfaces = false;
    std::vector<int> interfaceBodyIds;
    std::vector<std::vector<int>> interfaceJointGroups;
    QByteArray sourceBrep; // Snapshot for automatic tetra meshing in worker thread.
    QString meshWorkerPath;
};

// 计算离线缩减和在线动力学共用的附着节点组。
std::vector<std::vector<int>> resolveFlexAttachmentGroups(const NativeFlexGeometry& source, QStringList& diagnostics);

struct CablePartSet;
struct NativeMotionGeometry {
    QStringList diagnostics;
    std::map<int, NativeTriangleMesh> bodyMeshes;
    std::shared_ptr<const CablePartSet> cableParts;
    std::map<int, NativeJointGeometry> joints;
    // 只认本次装配计算出的等效力，防止修改面或表达式后复用旧的面积、方向与形心。
    std::map<int,QJsonObject> preparedPressures;
    std::vector<NativeFlexGeometry> flexBodies;
    std::map<int, NativeFlexGeometry> reducedAutoFlexSources; // Temporary importedMnfId -> original AutoFlex mesh/material
};

} // namespace MotionOcc
