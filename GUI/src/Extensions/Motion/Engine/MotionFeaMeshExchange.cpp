#pragma execution_character_set("utf-8")

#include "MotionFeaMeshExchange.h"

#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"
#include "mModelData.h"
#include "mMotionAutoFlex.h"
#include "mMotionAutoFlexManager.h"
#include "mMotionBody.h"
#include "mMotionBodyManager.h"

#include <Eigen/Dense>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <unordered_map>

namespace MxMotionExt
{
    namespace
    {
        // 解析含 Nastran 紧凑指数写法（如 "1.234-5" / "-2.5+3" / "1.0D+05"）的浮点数
        bool parseFeaDouble(QString token, double& outVal)
        {
            token = token.trimmed();
            if (token.isEmpty())
                return false;
            token.replace(QLatin1Char('D'), QLatin1Char('E'), Qt::CaseInsensitive);
            bool ok = false;
            outVal = token.toDouble(&ok);
            if (ok && std::isfinite(outVal))
                return true;

            // Nastran 省略 'E' 的科学计数法：例如 "-1.25-3" -> "-1.25E-3"
            for (int i = 1; i < token.size(); ++i)
            {
                const QChar c = token[i];
                const QChar prev = token[i - 1];
                if ((c == QLatin1Char('+') || c == QLatin1Char('-'))
                    && prev != QLatin1Char('e') && prev != QLatin1Char('E'))
                {
                    token.insert(i, QLatin1Char('E'));
                    outVal = token.toDouble(&ok);
                    return ok && std::isfinite(outVal);
                }
            }
            return false;
        }

        struct RawParsedMesh
        {
            QString vendorFormat;
            std::map<int, std::array<double, 3>> nodesById;
            std::vector<std::array<int, 4>> tetsByExtId;
            bool hasE = false;
            bool hasNu = false;
            bool hasRho = false;
            double E = 2.1e5;
            double nu = 0.3;
            double rho = 7.85e-6;
        };

        bool parseMxSimMx(const QStringList& lines, RawParsedMesh& raw)
        {
            raw.vendorFormat = QStringLiteral("MxSim");
            enum class Section { None, Node, ElementTet4, ElementTet10, Material, Density };
            Section sec = Section::None;

            for (const QString& rawLine : lines)
            {
                const QString trimmed = rawLine.trimmed();
                if (trimmed.isEmpty() || trimmed.startsWith(QStringLiteral("**")))
                    continue;

                if (trimmed.startsWith(QLatin1Char('*')))
                {
                    const QString upper = trimmed.toUpper();
                    if (upper.startsWith(QStringLiteral("*END*")))
                    {
                        break;
                    }
                    else if (upper.startsWith(QStringLiteral("*NODE"))
                             && !upper.startsWith(QStringLiteral("*NODALLOAD"))
                             && !upper.startsWith(QStringLiteral("*NODESURFACE")))
                    {
                        sec = Section::Node;
                    }
                    else if (upper.startsWith(QStringLiteral("*ELEMENT")))
                    {
                        if (upper.contains(QStringLiteral("D3T10")) || upper.contains(QStringLiteral("C3D10")))
                            sec = Section::ElementTet10;
                        else if (upper.contains(QStringLiteral("D3T4")) || upper.contains(QStringLiteral("C3D4")))
                            sec = Section::ElementTet4;
                        else
                            sec = Section::None;
                    }
                    else if (upper.startsWith(QStringLiteral("*MATERIAL")))
                    {
                        sec = Section::Material;
                    }
                    else if (upper.startsWith(QStringLiteral("*DENSITY")))
                    {
                        sec = Section::Density;
                    }
                    else
                    {
                        sec = Section::None;
                    }
                    continue;
                }

                const QStringList parts = trimmed.split(QLatin1Char(','), QString::SkipEmptyParts);
                if (sec == Section::Node && parts.size() >= 4)
                {
                    bool okId = false;
                    const int nid = parts[0].trimmed().toInt(&okId);
                    double x = 0.0, y = 0.0, z = 0.0;
                    if (okId && nid > 0 && parseFeaDouble(parts[1], x)
                        && parseFeaDouble(parts[2], y) && parseFeaDouble(parts[3], z))
                    {
                        raw.nodesById[nid] = {x, y, z};
                    }
                }
                else if ((sec == Section::ElementTet4 && parts.size() >= 5)
                         || (sec == Section::ElementTet10 && parts.size() >= 11))
                {
                    const int n1 = parts[1].trimmed().toInt();
                    const int n2 = parts[2].trimmed().toInt();
                    const int n3 = parts[3].trimmed().toInt();
                    const int n4 = parts[4].trimmed().toInt();
                    if (n1 > 0 && n2 > 0 && n3 > 0 && n4 > 0)
                        raw.tetsByExtId.push_back({n1, n2, n3, n4});
                }
                else if (sec == Section::Material && parts.size() >= 2)
                {
                    double eVal = 0.0, nuVal = 0.3;
                    if (parseFeaDouble(parts[0], eVal) && parseFeaDouble(parts[1], nuVal) && eVal > 0.0)
                    {
                        raw.E = eVal;
                        raw.nu = nuVal;
                        raw.hasE = true;
                        raw.hasNu = true;
                        sec = Section::None;
                    }
                }
                else if (sec == Section::Density && !parts.isEmpty())
                {
                    double rhoVal = 0.0;
                    if (parseFeaDouble(parts[0], rhoVal) && rhoVal > 0.0)
                    {
                        raw.rho = rhoVal;
                        raw.hasRho = true;
                        sec = Section::None;
                    }
                }
            }
            return !raw.nodesById.empty() && !raw.tetsByExtId.empty();
        }

        bool parseAbaqusInp(const QStringList& lines, RawParsedMesh& raw)
        {
            raw.vendorFormat = QStringLiteral("Abaqus");
            enum class Section { None, Node, ElementTet4, ElementTet10, Elastic, Density };
            Section sec = Section::None;
            QVector<int> pendingElemTokens;

            for (const QString& rawLine : lines)
            {
                const QString trimmed = rawLine.trimmed();
                if (trimmed.isEmpty() || trimmed.startsWith(QStringLiteral("**")))
                    continue;

                if (trimmed.startsWith(QLatin1Char('*')))
                {
                    pendingElemTokens.clear();
                    const QString upper = trimmed.toUpper();
                    if (upper.startsWith(QStringLiteral("*NODE")) && !upper.startsWith(QStringLiteral("*NODE OUTPUT"))
                        && !upper.startsWith(QStringLiteral("*NODE PRINT")))
                    {
                        sec = Section::Node;
                    }
                    else if (upper.startsWith(QStringLiteral("*ELEMENT")))
                    {
                        if (upper.contains(QStringLiteral("C3D10")))
                            sec = Section::ElementTet10;
                        else if (upper.contains(QStringLiteral("C3D4")))
                            sec = Section::ElementTet4;
                        else
                            sec = Section::None;
                    }
                    else if (upper.startsWith(QStringLiteral("*ELASTIC")))
                    {
                        sec = Section::Elastic;
                    }
                    else if (upper.startsWith(QStringLiteral("*DENSITY")))
                    {
                        sec = Section::Density;
                    }
                    else
                    {
                        sec = Section::None;
                    }
                    continue;
                }

                const QStringList parts = trimmed.split(QLatin1Char(','), QString::SkipEmptyParts);
                if (sec == Section::Node)
                {
                    if (parts.size() >= 4)
                    {
                        bool okId = false;
                        const int nid = parts[0].trimmed().toInt(&okId);
                        double x = 0.0, y = 0.0, z = 0.0;
                        if (okId && nid > 0 && parseFeaDouble(parts[1], x)
                            && parseFeaDouble(parts[2], y) && parseFeaDouble(parts[3], z))
                        {
                            raw.nodesById[nid] = {x, y, z};
                        }
                    }
                }
                else if (sec == Section::ElementTet4 || sec == Section::ElementTet10)
                {
                    const int neededTokens = (sec == Section::ElementTet10) ? 11 : 5; // eid + 4 or 10 nodes
                    for (const QString& p : parts)
                    {
                        bool ok = false;
                        const int v = p.trimmed().toInt(&ok);
                        if (ok)
                            pendingElemTokens.push_back(v);
                    }
                    if (pendingElemTokens.size() >= neededTokens)
                    {
                        raw.tetsByExtId.push_back({
                            pendingElemTokens[1],
                            pendingElemTokens[2],
                            pendingElemTokens[3],
                            pendingElemTokens[4]
                        });
                        pendingElemTokens.clear();
                    }
                }
                else if (sec == Section::Elastic)
                {
                    double eVal = 0.0, nuVal = 0.3;
                    if (parts.size() >= 2 && parseFeaDouble(parts[0], eVal) && parseFeaDouble(parts[1], nuVal) && eVal > 0.0)
                    {
                        raw.E = eVal;
                        raw.nu = nuVal;
                        raw.hasE = true;
                        raw.hasNu = true;
                        sec = Section::None;
                    }
                }
                else if (sec == Section::Density)
                {
                    double rhoVal = 0.0;
                    if (!parts.isEmpty() && parseFeaDouble(parts[0], rhoVal) && rhoVal > 0.0)
                    {
                        raw.rho = rhoVal;
                        raw.hasRho = true;
                        sec = Section::None;
                    }
                }
            }
            return !raw.nodesById.empty() && !raw.tetsByExtId.empty();
        }

        bool parseAnsysCdb(const QStringList& lines, RawParsedMesh& raw)
        {
            raw.vendorFormat = QStringLiteral("ANSYS");
            enum class BlockMode { None, NBlock, EBlock };
            BlockMode mode = BlockMode::None;
            const QRegularExpression wsRe(QStringLiteral("\\s+"));

            for (int li = 0; li < lines.size(); ++li)
            {
                const QString trimmed = lines[li].trimmed();
                if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('!')))
                    continue;
                const QString upper = trimmed.toUpper();

                if (mode == BlockMode::NBlock)
                {
                    if (trimmed.startsWith(QLatin1Char('(')))
                        continue; // Fortran 格式声明行，如 (3i9,6e21.13e3)
                    if (trimmed == QLatin1String("-1") || upper.startsWith(QStringLiteral("N,R5"))
                        || upper.startsWith(QStringLiteral("EBLOCK")) || upper.startsWith(QStringLiteral("/")))
                    {
                        mode = BlockMode::None;
                        if (!upper.startsWith(QStringLiteral("EBLOCK")))
                            continue;
                    }
                    else
                    {
                        const QStringList toks = trimmed.split(wsRe, QString::SkipEmptyParts);
                        // NBLOCK 每行通常为: nodeId solidId lineId x y z (或 nodeId x y z)
                        if (toks.size() >= 6)
                        {
                            bool okId = false;
                            const int nid = toks[0].toInt(&okId);
                            double x = 0.0, y = 0.0, z = 0.0;
                            if (okId && nid > 0 && parseFeaDouble(toks[3], x)
                                && parseFeaDouble(toks[4], y) && parseFeaDouble(toks[5], z))
                            {
                                raw.nodesById[nid] = {x, y, z};
                            }
                        }
                        else if (toks.size() >= 4)
                        {
                            bool okId = false;
                            const int nid = toks[0].toInt(&okId);
                            double x = 0.0, y = 0.0, z = 0.0;
                            if (okId && nid > 0 && parseFeaDouble(toks[1], x)
                                && parseFeaDouble(toks[2], y) && parseFeaDouble(toks[3], z))
                            {
                                raw.nodesById[nid] = {x, y, z};
                            }
                        }
                        continue;
                    }
                }

                if (mode == BlockMode::EBlock)
                {
                    if (trimmed.startsWith(QLatin1Char('(')))
                        continue;
                    if (trimmed == QLatin1String("-1") || upper.startsWith(QStringLiteral("EN,R5"))
                        || upper.startsWith(QStringLiteral("/")))
                    {
                        mode = BlockMode::None;
                        continue;
                    }
                    const QStringList toks = trimmed.split(wsRe, QString::SkipEmptyParts);
                    QVector<int> ints;
                    bool allInt = true;
                    for (const QString& tk : toks)
                    {
                        bool ok = false;
                        const int v = tk.toInt(&ok);
                        if (!ok) { allInt = false; break; }
                        ints.push_back(v);
                    }
                    if (allInt && ints.size() >= 15)
                    {
                        // 标准 EBLOCK SOLID 格式: 11 个属性头 (mat,type,real,sec,esys,birth,solid,shape,nnodes,0,eid) + 节点列表
                        const int nNodesElem = ints[8];
                        if (nNodesElem == 4 || nNodesElem == 10)
                        {
                            raw.tetsByExtId.push_back({ints[11], ints[12], ints[13], ints[14]});
                            if (nNodesElem == 10 && ints.size() < 21 && li + 1 < lines.size())
                                ++li; // 跳过二次四面体中间节点续行
                        }
                        else if (nNodesElem == 8 && ints.size() >= 19)
                        {
                            // SOLID185 退化四面体: [n0, n1, n2, n2, n3, n3, n3, n3]
                            if (ints[13] == ints[14] && ints[15] == ints[16] && ints[16] == ints[17] && ints[17] == ints[18])
                                raw.tetsByExtId.push_back({ints[11], ints[12], ints[13], ints[15]});
                        }
                    }
                    else if (allInt && ints.size() == 5)
                    {
                        // 精简 EBLOCK: eid n1 n2 n3 n4
                        raw.tetsByExtId.push_back({ints[1], ints[2], ints[3], ints[4]});
                    }
                    continue;
                }

                if (upper.startsWith(QStringLiteral("NBLOCK")))
                {
                    mode = BlockMode::NBlock;
                    continue;
                }
                if (upper.startsWith(QStringLiteral("EBLOCK")))
                {
                    mode = BlockMode::EBlock;
                    continue;
                }

                // 经典 APDL 命令格式: N, nodeId, x, y, z  |  EN, eid, i, j, k, l  |  E, i, j, k, l  |  MP, EX/PRXY/DENS, matId, val
                const QStringList csv = trimmed.split(QLatin1Char(','));
                const QString cmd = csv.first().trimmed().toUpper();
                if (cmd == QLatin1String("N") && csv.size() >= 5)
                {
                    bool okId = false;
                    const int nid = csv[1].trimmed().toInt(&okId);
                    double x = 0.0, y = 0.0, z = 0.0;
                    if (okId && nid > 0 && parseFeaDouble(csv[2], x)
                        && parseFeaDouble(csv[3], y) && parseFeaDouble(csv[4], z))
                    {
                        raw.nodesById[nid] = {x, y, z};
                    }
                }
                else if (cmd == QLatin1String("EN") && csv.size() >= 6)
                {
                    const int n1 = csv[2].trimmed().toInt();
                    const int n2 = csv[3].trimmed().toInt();
                    const int n3 = csv[4].trimmed().toInt();
                    const int n4 = (csv.size() >= 9 && csv[4].trimmed() == csv[5].trimmed())
                        ? csv[6].trimmed().toInt()
                        : csv[5].trimmed().toInt();
                    if (n1 > 0 && n2 > 0 && n3 > 0 && n4 > 0)
                        raw.tetsByExtId.push_back({n1, n2, n3, n4});
                }
                else if (cmd == QLatin1String("E") && csv.size() >= 5)
                {
                    const int n1 = csv[1].trimmed().toInt();
                    const int n2 = csv[2].trimmed().toInt();
                    const int n3 = csv[3].trimmed().toInt();
                    const int n4 = (csv.size() >= 8 && csv[3].trimmed() == csv[4].trimmed())
                        ? csv[5].trimmed().toInt()
                        : csv[4].trimmed().toInt();
                    if (n1 > 0 && n2 > 0 && n3 > 0 && n4 > 0)
                        raw.tetsByExtId.push_back({n1, n2, n3, n4});
                }
                else if ((cmd == QLatin1String("MP") || cmd == QLatin1String("MPDATA")) && csv.size() >= 4)
                {
                    const QString prop = csv[1].trimmed().toUpper();
                    double val = 0.0;
                    if (parseFeaDouble(csv.last(), val) && val > 0.0)
                    {
                        if (prop == QLatin1String("EX")) { raw.E = val; raw.hasE = true; }
                        else if (prop == QLatin1String("PRXY") || prop == QLatin1String("NUXY")) { raw.nu = val; raw.hasNu = true; }
                        else if (prop == QLatin1String("DENS")) { raw.rho = val; raw.hasRho = true; }
                    }
                }
            }
            return !raw.nodesById.empty() && !raw.tetsByExtId.empty();
        }

        QStringList splitNastranFields(const QString& line)
        {
            if (line.contains(QLatin1Char(',')))
                return line.split(QLatin1Char(','));

            QStringList fields;
            const bool longField = line.left(8).contains(QLatin1Char('*'));
            fields.push_back(line.mid(0, 8).trimmed());
            const int width = longField ? 16 : 8;
            const int maxCols = longField ? 4 : 8;
            int pos = 8;
            for (int c = 0; c < maxCols && pos < line.size(); ++c, pos += width)
                fields.push_back(line.mid(pos, width).trimmed());
            return fields;
        }

        bool parseNastranBdf(const QStringList& lines, RawParsedMesh& raw)
        {
            raw.vendorFormat = QStringLiteral("Nastran");
            for (int i = 0; i < lines.size(); ++i)
            {
                const QString rawLine = lines[i];
                const QString trimmed = rawLine.trimmed();
                if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('$')))
                    continue;

                const QStringList f = splitNastranFields(rawLine);
                if (f.isEmpty())
                    continue;
                const QString card = f[0].trimmed().toUpper();

                if (card == QLatin1String("GRID") && f.size() >= 6)
                {
                    const int nid = f[1].trimmed().toInt();
                    double x = 0.0, y = 0.0, z = 0.0;
                    if (nid > 0 && parseFeaDouble(f[3], x) && parseFeaDouble(f[4], y) && parseFeaDouble(f[5], z))
                        raw.nodesById[nid] = {x, y, z};
                }
                else if (card == QLatin1String("GRID*") && f.size() >= 5 && i + 1 < lines.size())
                {
                    const QStringList f2 = splitNastranFields(lines[++i]);
                    const int nid = f[1].trimmed().toInt();
                    double x = 0.0, y = 0.0, z = 0.0;
                    if (nid > 0 && f2.size() >= 2 && parseFeaDouble(f[3], x)
                        && parseFeaDouble(f[4], y) && parseFeaDouble(f2[1], z))
                    {
                        raw.nodesById[nid] = {x, y, z};
                    }
                }
                else if (card == QLatin1String("CTETRA") && f.size() >= 7)
                {
                    const int n1 = f[3].trimmed().toInt();
                    const int n2 = f[4].trimmed().toInt();
                    const int n3 = f[5].trimmed().toInt();
                    const int n4 = f[6].trimmed().toInt();
                    if (n1 > 0 && n2 > 0 && n3 > 0 && n4 > 0)
                        raw.tetsByExtId.push_back({n1, n2, n3, n4});
                }
                else if (card == QLatin1String("MAT1") && f.size() >= 6)
                {
                    double eVal = 0.0, nuVal = 0.0, rhoVal = 0.0;
                    if (parseFeaDouble(f[2], eVal) && eVal > 0.0) { raw.E = eVal; raw.hasE = true; }
                    if (parseFeaDouble(f[4], nuVal) && nuVal > -1.0 && nuVal < 0.5) { raw.nu = nuVal; raw.hasNu = true; }
                    if (parseFeaDouble(f[5], rhoVal) && rhoVal > 0.0) { raw.rho = rhoVal; raw.hasRho = true; }
                }
            }
            return !raw.nodesById.empty() && !raw.tetsByExtId.empty();
        }

        void computeMeshMassProperties(FeaTetraMeshData& mesh)
        {
            const int nNodes = mesh.nodeCount();
            const int nTets = mesh.elementCount();
            if (nNodes <= 0)
                return;

            mesh.bboxMinMm = {std::numeric_limits<double>::infinity(),
                              std::numeric_limits<double>::infinity(),
                              std::numeric_limits<double>::infinity()};
            mesh.bboxMaxMm = {-std::numeric_limits<double>::infinity(),
                              -std::numeric_limits<double>::infinity(),
                              -std::numeric_limits<double>::infinity()};

            for (int i = 0; i < nNodes; ++i)
            {
                for (int d = 0; d < 3; ++d)
                {
                    const double v = mesh.nodesMm[static_cast<std::size_t>(3 * i + d)];
                    mesh.bboxMinMm[static_cast<std::size_t>(d)] = std::min(mesh.bboxMinMm[static_cast<std::size_t>(d)], v);
                    mesh.bboxMaxMm[static_cast<std::size_t>(d)] = std::max(mesh.bboxMaxMm[static_cast<std::size_t>(d)], v);
                }
            }

            double totalVol = 0.0;
            Eigen::Vector3d weightedCentroid = Eigen::Vector3d::Zero();
            for (int e = 0; e < nTets; ++e)
            {
                int i0 = mesh.tetrahedra[static_cast<std::size_t>(4 * e)];
                int i1 = mesh.tetrahedra[static_cast<std::size_t>(4 * e + 1)];
                int i2 = mesh.tetrahedra[static_cast<std::size_t>(4 * e + 2)];
                int i3 = mesh.tetrahedra[static_cast<std::size_t>(4 * e + 3)];

                const Eigen::Vector3d a(mesh.nodesMm[3 * i0], mesh.nodesMm[3 * i0 + 1], mesh.nodesMm[3 * i0 + 2]);
                const Eigen::Vector3d b(mesh.nodesMm[3 * i1], mesh.nodesMm[3 * i1 + 1], mesh.nodesMm[3 * i1 + 2]);
                const Eigen::Vector3d c(mesh.nodesMm[3 * i2], mesh.nodesMm[3 * i2 + 1], mesh.nodesMm[3 * i2 + 2]);
                const Eigen::Vector3d d(mesh.nodesMm[3 * i3], mesh.nodesMm[3 * i3 + 1], mesh.nodesMm[3 * i3 + 2]);

                double det6 = (b - a).cross(c - a).dot(d - a);
                if (det6 < 0.0)
                {
                    std::swap(mesh.tetrahedra[static_cast<std::size_t>(4 * e + 2)],
                              mesh.tetrahedra[static_cast<std::size_t>(4 * e + 3)]);
                    det6 = -det6;
                }
                const double vol = det6 / 6.0;
                totalVol += vol;
                weightedCentroid += vol * 0.25 * (a + b + c + d);
            }

            mesh.totalVolumeMm3 = totalVol;
            Eigen::Vector3d com = (totalVol > 1e-12)
                ? Eigen::Vector3d(weightedCentroid / totalVol)
                : Eigen::Vector3d(0.5 * (Eigen::Vector3d(mesh.bboxMinMm[0], mesh.bboxMinMm[1], mesh.bboxMinMm[2]) +
                                         Eigen::Vector3d(mesh.bboxMaxMm[0], mesh.bboxMaxMm[1], mesh.bboxMaxMm[2])));
            mesh.centroidMm = {com.x(), com.y(), com.z()};

            // 基于四面体四点精确二阶矩积分计算绕质心惯量张量
            Eigen::Matrix3d inertia = Eigen::Matrix3d::Zero();
            const double rho = (mesh.densityKgMm3 > 0.0) ? mesh.densityKgMm3 : 7.85e-6;
            for (int e = 0; e < nTets; ++e)
            {
                const int idx[4] = {
                    mesh.tetrahedra[static_cast<std::size_t>(4 * e)],
                    mesh.tetrahedra[static_cast<std::size_t>(4 * e + 1)],
                    mesh.tetrahedra[static_cast<std::size_t>(4 * e + 2)],
                    mesh.tetrahedra[static_cast<std::size_t>(4 * e + 3)]
                };
                Eigen::Vector3d v[4];
                for (int k = 0; k < 4; ++k)
                {
                    v[k] = Eigen::Vector3d(
                        mesh.nodesMm[3 * idx[k]],
                        mesh.nodesMm[3 * idx[k] + 1],
                        mesh.nodesMm[3 * idx[k] + 2]) - com;
                }
                const double vol = std::abs((v[1] - v[0]).cross(v[2] - v[0]).dot(v[3] - v[0])) / 6.0;
                if (vol <= 0.0)
                    continue;
                Eigen::Matrix3d cov = Eigen::Matrix3d::Zero();
                for (int p = 0; p < 4; ++p)
                {
                    for (int q = 0; q < 4; ++q)
                        cov += ((p == q) ? 2.0 : 1.0) * (v[p] * v[q].transpose());
                }
                cov *= (rho * vol / 20.0);
                inertia += cov.trace() * Eigen::Matrix3d::Identity() - cov;
            }
            mesh.inertiaAboutCentroidKgMm2 = {
                std::max(1e-6, inertia(0, 0)),
                std::max(1e-6, inertia(1, 1)),
                std::max(1e-6, inertia(2, 2)),
                inertia(0, 1),
                inertia(0, 2),
                inertia(1, 2)
            };
        }
    } // namespace

    bool MotionFeaMeshExchange::importFeaTetraMesh(
        const QString& filePath,
        FeaTetraMeshData& outMesh,
        QString* outError)
    {
        outMesh = FeaTetraMeshData{};
        outMesh.sourceFilePath = filePath;

        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly))
        {
            if (outError)
                *outError = QStringLiteral("无法打开有限元模型文件: %1").arg(filePath);
            return false;
        }
        const QString content = QString::fromUtf8(f.readAll());
        f.close();

        const QStringList lines = content.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), QString::KeepEmptyParts);
        const QString ext = QFileInfo(filePath).suffix().trimmed().toLower();

        RawParsedMesh raw;
        bool parsedOk = false;
        if (ext == QLatin1String("mx")
            || content.contains(QStringLiteral("*implicit_analysis"), Qt::CaseInsensitive)
            || content.contains(QStringLiteral("D3T4"), Qt::CaseInsensitive))
        {
            parsedOk = parseMxSimMx(lines, raw);
        }
        else if (ext == QLatin1String("bdf") || ext == QLatin1String("nas")
                 || content.contains(QStringLiteral("CTETRA"), Qt::CaseInsensitive))
        {
            parsedOk = parseNastranBdf(lines, raw);
        }
        else if (ext == QLatin1String("cdb") || ext == QLatin1String("ans")
                 || content.contains(QStringLiteral("NBLOCK"), Qt::CaseInsensitive)
                 || content.contains(QStringLiteral("EBLOCK"), Qt::CaseInsensitive))
        {
            parsedOk = parseAnsysCdb(lines, raw);
        }
        else
        {
            parsedOk = parseAbaqusInp(lines, raw);
            if (!parsedOk)
                parsedOk = parseMxSimMx(lines, raw);
            if (!parsedOk)
                parsedOk = parseAnsysCdb(lines, raw);
            if (!parsedOk)
                parsedOk = parseNastranBdf(lines, raw);
        }

        if (!parsedOk || raw.nodesById.size() < 4 || raw.tetsByExtId.empty())
        {
            if (outError)
            {
                *outError = QStringLiteral("未在文件中解析到有效的四面体有限元网格（支持 MxSim *node/*element D3T4、"
                                           "INP *NODE/*ELEMENT C3D4/C3D10、CDB NBLOCK/EBLOCK/N/EN、BDF GRID/CTETRA）: %1")
                                .arg(filePath);
            }
            return false;
        }

        std::unordered_map<int, int> extToLocal;
        extToLocal.reserve(raw.nodesById.size());
        outMesh.externalNodeIds.reserve(static_cast<int>(raw.nodesById.size()));
        outMesh.nodesMm.reserve(raw.nodesById.size() * 3);

        int localIdx = 0;
        for (const auto& kv : raw.nodesById)
        {
            extToLocal[kv.first] = localIdx++;
            outMesh.externalNodeIds.push_back(kv.first);
            outMesh.nodesMm.push_back(kv.second[0]);
            outMesh.nodesMm.push_back(kv.second[1]);
            outMesh.nodesMm.push_back(kv.second[2]);
        }

        outMesh.tetrahedra.reserve(raw.tetsByExtId.size() * 4);
        for (const auto& tet : raw.tetsByExtId)
        {
            const auto it0 = extToLocal.find(tet[0]);
            const auto it1 = extToLocal.find(tet[1]);
            const auto it2 = extToLocal.find(tet[2]);
            const auto it3 = extToLocal.find(tet[3]);
            if (it0 == extToLocal.end() || it1 == extToLocal.end()
                || it2 == extToLocal.end() || it3 == extToLocal.end())
            {
                continue;
            }
            if (it0->second == it1->second || it0->second == it2->second || it0->second == it3->second
                || it1->second == it2->second || it1->second == it3->second || it2->second == it3->second)
            {
                continue;
            }
            outMesh.tetrahedra.push_back(it0->second);
            outMesh.tetrahedra.push_back(it1->second);
            outMesh.tetrahedra.push_back(it2->second);
            outMesh.tetrahedra.push_back(it3->second);
        }

        if (!outMesh.isValid())
        {
            if (outError)
                *outError = QStringLiteral("有限元四面体拓扑引用的节点编号不完整: %1").arg(filePath);
            return false;
        }

        outMesh.vendorFormat = raw.vendorFormat;
        outMesh.hasMaterial = (raw.hasE || raw.hasRho);
        outMesh.youngModulusMpa = raw.E;
        outMesh.poissonRatio = raw.nu;
        // 若外部模型以 tonne/mm^3 给出密度（如 7.85e-9 t/mm^3，且 E ~ 2.1e5 MPa），自动归一化为多体内部 kg/mm^3 (7.85e-6)
        if (raw.hasRho && raw.rho > 0.0 && raw.rho < 1e-7 && outMesh.youngModulusMpa > 1e3)
            outMesh.densityKgMm3 = raw.rho * 1000.0;
        else
            outMesh.densityKgMm3 = raw.rho;

        computeMeshMassProperties(outMesh);
        return true;
    }

    bool MotionFeaMeshExchange::exportFeaTetraMesh(
        const QString& filePath,
        const FeaTetraMeshData& mesh,
        const QString& vendorFormat,
        QString* outError)
    {
        if (!mesh.isValid())
        {
            if (outError)
                *outError = QStringLiteral("待导出的四面体网格为空或无效。");
            return false;
        }

        const QString fmt = vendorFormat.trimmed().toLower();
        QString text;
        QTextStream out(&text);

        const int nNodes = mesh.nodeCount();
        const int nTets = mesh.elementCount();
        auto extNodeId = [&](int idx) -> int {
            return (idx >= 0 && idx < mesh.externalNodeIds.size() && mesh.externalNodeIds[idx] > 0)
                ? mesh.externalNodeIds[idx]
                : (idx + 1);
        };

        if (fmt.contains(QStringLiteral("mx")) || filePath.endsWith(QStringLiteral(".mx"), Qt::CaseInsensitive))
        {
            out << "*implicit_analysis\r\n"
                << "*node\r\n";
            for (int i = 0; i < nNodes; ++i)
            {
                out << extNodeId(i) << ", "
                    << QString::number(mesh.nodesMm[3 * i], 'f', 7) << ", "
                    << QString::number(mesh.nodesMm[3 * i + 1], 'f', 7) << ", "
                    << QString::number(mesh.nodesMm[3 * i + 2], 'f', 7) << "\r\n";
            }
            out << "\r\n*element, type = D3T4, part = \"part1\", section = \"Property1\"\r\n";
            for (int e = 0; e < nTets; ++e)
            {
                out << (e + 1) << ", "
                    << extNodeId(mesh.tetrahedra[4 * e]) << ", "
                    << extNodeId(mesh.tetrahedra[4 * e + 1]) << ", "
                    << extNodeId(mesh.tetrahedra[4 * e + 2]) << ", "
                    << extNodeId(mesh.tetrahedra[4 * e + 3]) << "\r\n";
            }
            out << "\r\n*material, type = isolinearelastic, name = \"Material1\"\r\n"
                << QString::number(mesh.youngModulusMpa, 'g', 10) << ", "
                << QString::number(mesh.poissonRatio, 'g', 8) << "\r\n"
                << "*density\r\n"
                << QString::number(mesh.densityKgMm3 * 1e-3, 'g', 10) << "\r\n\r\n"
                << "*section, type = structural, name = \"Property1\", mat = \"Material1\"\r\n"
                << "*solidsection\r\n\r\n"
                << "*end*\r\n";
        }
        else if (fmt.contains(QStringLiteral("abaqus")) || filePath.endsWith(QStringLiteral(".inp"), Qt::CaseInsensitive))
        {
            out << "*HEADING\n"
                << "MxSim.Motion Flexible Body Tetrahedral Mesh Export (Units: mm, N, MPa, t/mm^3)\n"
                << "*NODE\n";
            for (int i = 0; i < nNodes; ++i)
            {
                out << extNodeId(i) << ", "
                    << QString::number(mesh.nodesMm[3 * i], 'g', 12) << ", "
                    << QString::number(mesh.nodesMm[3 * i + 1], 'g', 12) << ", "
                    << QString::number(mesh.nodesMm[3 * i + 2], 'g', 12) << "\n";
            }
            out << "*ELEMENT, TYPE=C3D4, ELSET=FLEX_BODY_SET\n";
            for (int e = 0; e < nTets; ++e)
            {
                out << (e + 1) << ", "
                    << extNodeId(mesh.tetrahedra[4 * e]) << ", "
                    << extNodeId(mesh.tetrahedra[4 * e + 1]) << ", "
                    << extNodeId(mesh.tetrahedra[4 * e + 2]) << ", "
                    << extNodeId(mesh.tetrahedra[4 * e + 3]) << "\n";
            }
            out << "*SOLID SECTION, ELSET=FLEX_BODY_SET, MATERIAL=FLEX_MAT\n"
                << "*MATERIAL, NAME=FLEX_MAT\n"
                << "*ELASTIC\n"
                << QString::number(mesh.youngModulusMpa, 'g', 10) << ", "
                << QString::number(mesh.poissonRatio, 'g', 8) << "\n"
                << "*DENSITY\n"
                << QString::number(mesh.densityKgMm3 * 1e-3, 'g', 10) << "\n";
        }
        else if (fmt.contains(QStringLiteral("ansys")) || filePath.endsWith(QStringLiteral(".cdb"), Qt::CaseInsensitive))
        {
            out << "! MxSim.Motion Flexible Body Tetrahedral Mesh Export for ANSYS\n"
                << "/PREP7\n"
                << "ET,1,SOLID285\n"
                << "MP,EX,1," << QString::number(mesh.youngModulusMpa, 'g', 10) << "\n"
                << "MP,PRXY,1," << QString::number(mesh.poissonRatio, 'g', 8) << "\n"
                << "MP,DENS,1," << QString::number(mesh.densityKgMm3 * 1e-3, 'g', 10) << "\n";
            for (int i = 0; i < nNodes; ++i)
            {
                out << "N," << extNodeId(i) << ","
                    << QString::number(mesh.nodesMm[3 * i], 'g', 12) << ","
                    << QString::number(mesh.nodesMm[3 * i + 1], 'g', 12) << ","
                    << QString::number(mesh.nodesMm[3 * i + 2], 'g', 12) << "\n";
            }
            out << "TYPE,1\nMAT,1\n";
            for (int e = 0; e < nTets; ++e)
            {
                out << "EN," << (e + 1) << ","
                    << extNodeId(mesh.tetrahedra[4 * e]) << ","
                    << extNodeId(mesh.tetrahedra[4 * e + 1]) << ","
                    << extNodeId(mesh.tetrahedra[4 * e + 2]) << ","
                    << extNodeId(mesh.tetrahedra[4 * e + 3]) << "\n";
            }
            out << "FINISH\n";
        }
        else
        {
            out << "$ MxSim.Motion Flexible Body Tetrahedral Mesh Export for Nastran\n"
                << "BEGIN BULK\n"
                << "MAT1,1," << QString::number(mesh.youngModulusMpa, 'g', 10) << ",,"
                << QString::number(mesh.poissonRatio, 'g', 8) << ","
                << QString::number(mesh.densityKgMm3 * 1e-3, 'g', 10) << "\n"
                << "PSOLID,1,1\n";
            for (int i = 0; i < nNodes; ++i)
            {
                out << "GRID," << extNodeId(i) << ",0,"
                    << QString::number(mesh.nodesMm[3 * i], 'g', 12) << ","
                    << QString::number(mesh.nodesMm[3 * i + 1], 'g', 12) << ","
                    << QString::number(mesh.nodesMm[3 * i + 2], 'g', 12) << "\n";
            }
            for (int e = 0; e < nTets; ++e)
            {
                out << "CTETRA," << (e + 1) << ",1,"
                    << extNodeId(mesh.tetrahedra[4 * e]) << ","
                    << extNodeId(mesh.tetrahedra[4 * e + 1]) << ","
                    << extNodeId(mesh.tetrahedra[4 * e + 2]) << ","
                    << extNodeId(mesh.tetrahedra[4 * e + 3]) << "\n";
            }
            out << "ENDDATA\n";
        }

        out.flush();
        QSaveFile sf(filePath);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate) || sf.write(text.toUtf8()) < 0 || !sf.commit())
        {
            if (outError)
                *outError = QStringLiteral("写入有限元网格文件失败: %1").arg(filePath);
            return false;
        }
        return true;
    }

    int MotionFeaMeshExchange::bindFeaMeshToAutoFlexBody(
        ModelData::mModelData* model,
        MotionModelRecord& rec,
        const FeaTetraMeshData& mesh,
        int targetBodyId,
        int modeCount,
        const QString& customFlexName,
        QString* outError)
    {
        if (!model || !mesh.isValid())
        {
            if (outError)
                *outError = QStringLiteral("当前模型为空或导入的有限元四面体网格无效。");
            return -1;
        }

        auto& bodyMgr = rec.bodies;
        int resolvedBodyId = targetBodyId;
        MechMotionData::mMotionBody* body = (resolvedBodyId >= 0) ? bodyMgr.getData(resolvedBodyId) : nullptr;
        if (!body)
        {
            resolvedBodyId = bodyMgr.createID();
            const QString baseTitle = QFileInfo(mesh.sourceFilePath).completeBaseName().trimmed();
            const QString bodyName = baseTitle.isEmpty()
                ? QStringLiteral("有限元运动体_%1").arg(resolvedBodyId)
                : QStringLiteral("%1_运动体").arg(baseTitle);
            body = new MechMotionData::mMotionBody(resolvedBodyId, bodyName);
            body->setIsFixed(false);
            body->setIsCustomMassProps(true);
            const double massKg = std::max(1e-6, mesh.totalVolumeMm3 * mesh.densityKgMm3);
            body->setMass(massKg);
            body->setCenterOfMass(QVector3D(
                static_cast<float>(mesh.centroidMm[0]),
                static_cast<float>(mesh.centroidMm[1]),
                static_cast<float>(mesh.centroidMm[2])));
            // mMotionBody::setInertia 顺序: [Ixx, Iyy, Izz, Ixy, Iyz, Izx]
            body->setInertia({
                mesh.inertiaAboutCentroidKgMm2[0],
                mesh.inertiaAboutCentroidKgMm2[1],
                mesh.inertiaAboutCentroidKgMm2[2],
                mesh.inertiaAboutCentroidKgMm2[3],
                mesh.inertiaAboutCentroidKgMm2[5],
                mesh.inertiaAboutCentroidKgMm2[4]
            });
            bodyMgr.addData(body);
        }

        auto& flexMgr = rec.autoFlexes;
        int flexId = -1;
        MechMotionData::mMotionAutoFlex* flexObj = nullptr;
        for (int existingId : flexMgr.getAllIDs())
        {
            const QJsonObject ext = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), existingId);
            if (ext.value(QStringLiteral("targetBodyId")).toInt(-1) == resolvedBodyId)
            {
                flexId = existingId;
                flexObj = flexMgr.getData(existingId);
                break;
            }
        }

        const bool isNewFlex = (flexObj == nullptr);
        if (isNewFlex)
        {
            flexId = flexMgr.createID();
            const QString flexName = customFlexName.trimmed().isEmpty()
                ? QStringLiteral("%1_有限元柔体(%2)").arg(body->getName(), feaFormatLabel(mesh.vendorFormat))
                : customFlexName.trimmed();
            flexObj = new MechMotionData::mMotionAutoFlex(flexId, flexName, true);
            flexObj->setModeCount(std::clamp(modeCount, 1, 64));
            flexObj->setOutputModeShapes(true);
            flexObj->setOutputStressStrain(true);
            flexObj->setEnabled(true);
            flexMgr.addData(flexObj);
        }
        else
        {
            flexObj->setModeCount(std::clamp(modeCount, 1, 64));
            flexObj->setOutputStressStrain(true);
            flexObj->setEnabled(true);
        }

        // 将关联关系同步登记至多体关系表 ({Physical_MotionAutoFlex, flexId} -> {Physical_MotionBody, resolvedBodyId})
        rec.relationMap.clearMotionRole(MxFunctions::Physical_MotionAutoFlex, flexId,
                                        MxFunctions::Physical_MotionBody, MxFunctions::MapRelation_None);
        rec.relationMap.appendMapRelation({MxFunctions::Physical_MotionAutoFlex, flexId},
                                          {MxFunctions::Physical_MotionBody, resolvedBodyId});

        syncRecordToDocument(model, rec);

        QJsonArray nodesJson;
        const int nNodes = mesh.nodeCount();
        for (int i = 0; i < nNodes; ++i)
        {
            nodesJson.append(QJsonArray{
                mesh.nodesMm[3 * i],
                mesh.nodesMm[3 * i + 1],
                mesh.nodesMm[3 * i + 2]
            });
        }

        QJsonArray tetsJson;
        const int nTets = mesh.elementCount();
        for (int e = 0; e < nTets; ++e)
        {
            tetsJson.append(QJsonArray{
                mesh.tetrahedra[4 * e],
                mesh.tetrahedra[4 * e + 1],
                mesh.tetrahedra[4 * e + 2],
                mesh.tetrahedra[4 * e + 3]
            });
        }

        QJsonArray nodeIdsJson;
        for (int i = 0; i < nNodes; ++i)
        {
            const int nid = (i < mesh.externalNodeIds.size() && mesh.externalNodeIds[i] > 0)
                ? mesh.externalNodeIds[i]
                : (i + 1);
            nodeIdsJson.append(nid);
        }

        QJsonObject extPatch{
            {QStringLiteral("targetBodyId"), resolvedBodyId},
            {QStringLiteral("modeCount"), std::clamp(modeCount, 1, 64)},
            {QStringLiteral("outputStressStrain"), true},
            {QStringLiteral("feaVendorFormat"), mesh.vendorFormat},
            {QStringLiteral("feaSourceFile"), QFileInfo(mesh.sourceFilePath).fileName()},
            {QStringLiteral("material"), QJsonObject{
                {QStringLiteral("youngModulus"), mesh.youngModulusMpa},
                {QStringLiteral("poissonRatio"), mesh.poissonRatio},
                {QStringLiteral("density"), mesh.densityKgMm3}
            }},
            {QStringLiteral("mesh"), QJsonObject{
                {QStringLiteral("nodes"), nodesJson},
                {QStringLiteral("tetrahedra"), tetsJson},
                {QStringLiteral("nodeIds"), nodeIdsJson}
            }}
        };
        setRecordExtensionFields(model, rec, QStringLiteral("autoFlexBodies"), flexId, extPatch);

        emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(model->getModelDataID());
        return flexId;
    }
} // namespace MxMotionExt
