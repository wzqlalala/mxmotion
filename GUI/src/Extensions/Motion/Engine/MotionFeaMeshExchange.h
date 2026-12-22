#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include <QString>
#include <QVector>
#include <array>
#include <vector>

namespace ModelData
{
    class mModelData;
}

namespace MxMotionExt
{
    struct MotionModelRecord;

    // 主流及自研有限元软件（MxSim .mx / Abaqus .inp / ANSYS .cdb / Nastran .bdf）四面体体网格与材料交换结构
    // 保留历史工程中的格式标识，面板、文件筛选器和新建对象名称采用文件格式。
    inline QString feaFormatLabel(const QString& source)
    {
        const auto code = source.trimmed();
        if (code.compare(QStringLiteral("Abaqus"), Qt::CaseInsensitive) == 0) return QStringLiteral("INP");
        if (code.compare(QStringLiteral("ANSYS"), Qt::CaseInsensitive) == 0) return QStringLiteral("CDB");
        if (code.compare(QStringLiteral("Nastran"), Qt::CaseInsensitive) == 0) return QStringLiteral("BDF");
        return code;
    }

    struct FeaTetraMeshData
    {
        QString vendorFormat;                 // "MxSim" / "Abaqus" / "ANSYS" / "Nastran"
        QString sourceFilePath;
        QVector<int> externalNodeIds;         // 原始有限元节点编号 (长度 = N)
        std::vector<double> nodesMm;          // 节点三维坐标 [x0,y0,z0, x1,y1,z1, ...] (长度 = 3*N, 单位 mm)
        std::vector<int> tetrahedra;          // 四节点四面体 0 基拓扑 [i0,i1,i2,i3, ...] (长度 = 4*M)
        bool hasMaterial = false;
        double youngModulusMpa = 2.1e5;       // 弹性模量 E (MPa)
        double poissonRatio = 0.3;            // 泊松比 nu
        double densityKgMm3 = 7.85e-6;        // 密度 rho (kg/mm^3)
        double totalVolumeMm3 = 0.0;
        std::array<double, 3> bboxMinMm{{0.0, 0.0, 0.0}};
        std::array<double, 3> bboxMaxMm{{0.0, 0.0, 0.0}};
        std::array<double, 3> centroidMm{{0.0, 0.0, 0.0}};
        std::array<double, 6> inertiaAboutCentroidKgMm2{{1.0, 1.0, 1.0, 0.0, 0.0, 0.0}}; // Ixx, Iyy, Izz, Ixy, Ixz, Iyz

        int nodeCount() const { return static_cast<int>(nodesMm.size() / 3); }
        int elementCount() const { return static_cast<int>(tetrahedra.size() / 4); }
        bool isValid() const { return nodeCount() >= 4 && elementCount() >= 1; }
    };

    class MX_EXT_MOTION_EXPORT MotionFeaMeshExchange
    {
    public:
        // 解析 Abaqus (*.inp)、ANSYS (*.cdb / *.ans) 或 Nastran (*.bdf / *.nas) 四面体体网格与材料属性
        static bool importFeaTetraMesh(
            const QString& filePath,
            FeaTetraMeshData& outMesh,
            QString* outError = nullptr);

        // 将四面体网格与材料导出为指定主流有限元格式 ("Abaqus" -> .inp, "ANSYS" -> .cdb, "Nastran" -> .bdf)
        static bool exportFeaTetraMesh(
            const QString& filePath,
            const FeaTetraMeshData& mesh,
            const QString& vendorFormat,
            QString* outError = nullptr);

        // 将导入的有限元四面体网格直接绑定或新建为多体系统中的自动柔性体（支持模态缩减与动态应力恢复）
        // targetBodyId < 0 时自动根据网格质量/质心/转动惯量新建对应运动体；返回自动柔性体 ID（失败返回 -1）
        static int bindFeaMeshToAutoFlexBody(
            ModelData::mModelData* model,
            MotionModelRecord& rec,
            const FeaTetraMeshData& mesh,
            int targetBodyId = -1,
            int modeCount = 6,
            const QString& customFlexName = {},
            QString* outError = nullptr);
    };
} // namespace MxMotionExt
