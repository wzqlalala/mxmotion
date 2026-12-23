#include "MotionJsonBridge.h"
#include "Engine/NativeMotionFormat.h"
#include "UI/MotionMigrationVisuals.h"
#include "mIMotionJsonFile.h"
#include "mOMotionJsonFile.h"
#include "mMeshData.h"
#include "mGlobalVarible.h"
#include "mMeshDataInStream.h"
#include "mMeshDataOutStream.h"
#include "mMotionFlexBridge.h"
#include "mGeoManager.h"
#include "mGeoPartManager.h"
#include "mGeoNeutralDataManager.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoEngineServices.h"
#include "mGlobalSignals.h"

#include "mMotionVectorForce.h"
#include "mMotionScalarForce.h"
#include "mMotionScalarTorque.h"
#include "mMotionThreePointForce.h"
#include "mMotionThreePointTorque.h"

#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QVector3D>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

using namespace MxFunctions;
using namespace MechMotionData;

namespace MxMotionExt
{
    namespace
    {
        const QStringList kCoSimNames{"Mechatronics", "Simulink", "FMU", "Custom"};
        const QStringList kExportNames{"PortList", "Signal"};
        const QStringList kHydraulicNames{"ValveControl", "PumpControl", "Custom"};
        const QStringList kAlgorithmNames{"PPO", "SAC", "DDPG", "TD3", "A3C"};
        const QStringList kEnvironmentNames{"Motion", "Trajectory", "Force", "Hybrid"};

        using Mat4d = std::array<double, 16>;

        Mat4d identityMat4d()
        {
            return {1.0, 0.0, 0.0, 0.0,
                    0.0, 1.0, 0.0, 0.0,
                    0.0, 0.0, 1.0, 0.0,
                    0.0, 0.0, 0.0, 1.0};
        }

        Mat4d normalizeOrIdentityMat4d(const Mat4d& m)
        {
            double maxAbs = 0.0;
            for (double v : m) {
                if (!std::isfinite(v))
                    return identityMat4d();
                maxAbs = std::max(maxAbs, std::abs(v));
            }
            if (maxAbs < 1e-14)
                return identityMat4d();
            const double rotNormSq = m[0] * m[0] + m[1] * m[1] + m[2] * m[2]
                                   + m[4] * m[4] + m[5] * m[5] + m[6] * m[6]
                                   + m[8] * m[8] + m[9] * m[9] + m[10] * m[10];
            if (rotNormSq < 1e-14)
                return identityMat4d();
            return m;
        }

        bool isIdentityMat4d(const Mat4d& raw, double tol = 1e-7)
        {
            const Mat4d m = normalizeOrIdentityMat4d(raw);
            const Mat4d id = identityMat4d();
            for (size_t i = 0; i < 16; ++i) {
                if (std::abs(m[i] - id[i]) > tol)
                    return false;
            }
            return true;
        }

        double maxAbsDiffMat4d(const Mat4d& aRaw, const Mat4d& bRaw)
        {
            const Mat4d a = normalizeOrIdentityMat4d(aRaw);
            const Mat4d b = normalizeOrIdentityMat4d(bRaw);
            double d = 0.0;
            for (size_t i = 0; i < 16; ++i)
                d = std::max(d, std::abs(a[i] - b[i]));
            return d;
        }

        Mat4d mulMat4d(const Mat4d& a, const Mat4d& b)
        {
            Mat4d out{};
            for (int r = 0; r < 4; ++r) {
                for (int c = 0; c < 4; ++c) {
                    out[r * 4 + c] = a[r * 4 + 0] * b[0 * 4 + c]
                                   + a[r * 4 + 1] * b[1 * 4 + c]
                                   + a[r * 4 + 2] * b[2 * 4 + c]
                                   + a[r * 4 + 3] * b[3 * 4 + c];
                }
            }
            return out;
        }

        Mat4d invertRigidOrAffineMat4d(const Mat4d& raw)
        {
            const Mat4d m = normalizeOrIdentityMat4d(raw);
            const double a00 = m[0], a01 = m[1], a02 = m[2];
            const double a10 = m[4], a11 = m[5], a12 = m[6];
            const double a20 = m[8], a21 = m[9], a22 = m[10];

            const double c00 =  (a11 * a22 - a12 * a21);
            const double c01 = -(a10 * a22 - a12 * a20);
            const double c02 =  (a10 * a21 - a11 * a20);
            const double det = a00 * c00 + a01 * c01 + a02 * c02;
            if (std::abs(det) < 1e-15 || !std::isfinite(det))
                return identityMat4d();

            const double invDet = 1.0 / det;
            Mat4d inv = identityMat4d();
            inv[0] = c00 * invDet;
            inv[1] = -(a01 * a22 - a02 * a21) * invDet;
            inv[2] =  (a01 * a12 - a02 * a11) * invDet;

            inv[4] = c01 * invDet;
            inv[5] =  (a00 * a22 - a02 * a20) * invDet;
            inv[6] = -(a00 * a12 - a02 * a10) * invDet;

            inv[8] = c02 * invDet;
            inv[9] = -(a00 * a21 - a01 * a20) * invDet;
            inv[10] = (a00 * a11 - a01 * a10) * invDet;

            const double tx = m[3], ty = m[7], tz = m[11];
            inv[3]  = -(inv[0] * tx + inv[1] * ty + inv[2]  * tz);
            inv[7]  = -(inv[4] * tx + inv[5] * ty + inv[6]  * tz);
            inv[11] = -(inv[8] * tx + inv[9] * ty + inv[10] * tz);
            return inv;
        }

        Mat4d computeGnPartWorldTransform(const GeoNeutralData::mGeoNeutralDataManager& dataMgr, int partId)
        {
            const GeoNeutralData::GN_Part* part = dataMgr.findPart(partId);
            if (!part)
                return identityMat4d();
            Mat4d world = normalizeOrIdentityMat4d(part->localTransform().matrix());
            QSet<int> visited;
            visited.insert(partId);
            const GeoNeutralData::GN_Part* cur = part;
            while (cur && !cur->parentId().empty()) {
                const int pId = cur->parentId().front();
                if (pId <= 0 || visited.contains(pId))
                    break;
                visited.insert(pId);
                const GeoNeutralData::GN_Part* parentPart = dataMgr.findPart(pId);
                if (!parentPart)
                    break;
                world = mulMat4d(normalizeOrIdentityMat4d(parentPart->localTransform().matrix()), world);
                cur = parentPart;
            }
            return world;
        }

        Mat4d computeGnPartParentWorldTransform(const GeoNeutralData::mGeoNeutralDataManager& dataMgr, int partId)
        {
            const GeoNeutralData::GN_Part* part = dataMgr.findPart(partId);
            if (!part || part->parentId().empty())
                return identityMat4d();
            const int pId = part->parentId().front();
            return (pId > 0) ? computeGnPartWorldTransform(dataMgr, pId) : identityMat4d();
        }

        bool computeDiscretePartBBox(const GeoNeutralData::GN_Part& part,
                                     QVector3D& outCenter,
                                     QVector3D& outSpan,
                                     const Mat4d* optionalOverlay = nullptr)
        {
            const auto& pts = part.getGeoDiscreteData().globalPoints;
            if (pts.size() < 2)
                return false;
            float minX = 1e30f, minY = 1e30f, minZ = 1e30f;
            float maxX = -1e30f, maxY = -1e30f, maxZ = -1e30f;
            int validCount = 0;
            for (const auto& kv : pts) {
                double x = kv.second.x();
                double y = kv.second.y();
                double z = kv.second.z();
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
                    continue;
                if (optionalOverlay) {
                    const Mat4d& m = *optionalOverlay;
                    const double nx = m[0] * x + m[1] * y + m[2]  * z + m[3];
                    const double ny = m[4] * x + m[5] * y + m[6]  * z + m[7];
                    const double nz = m[8] * x + m[9] * y + m[10] * z + m[11];
                    x = nx; y = ny; z = nz;
                }
                minX = std::min(minX, float(x)); maxX = std::max(maxX, float(x));
                minY = std::min(minY, float(y)); maxY = std::max(maxY, float(y));
                minZ = std::min(minZ, float(z)); maxZ = std::max(maxZ, float(z));
                ++validCount;
            }
            if (validCount < 2)
                return false;
            const QVector3D span(std::abs(maxX - minX), std::abs(maxY - minY), std::abs(maxZ - minZ));
            if (span.lengthSquared() <= 1e-10f)
                return false;
            outCenter = QVector3D(0.5f * (minX + maxX), 0.5f * (minY + maxY), 0.5f * (minZ + maxZ));
            outSpan = span;
            return true;
        }

        // 查询部件真实世界包围盒（规避宿主 mOccGeoInfoCalculator 跨清空/重开工程残留旧模型 PartID 异步缓存的缺陷）
        bool queryReliableCadPartBBox(ModelData::mModelData* model,
                                      GeoServer::mGeoEngineHandle* geoEngine,
                                      int pid,
                                      QVector3D& outCenter,
                                      QVector3D& outSpan,
                                      bool allowOnDemandTessellate = true)
        {
            if (model && model->getGeoManager()) {
                if (auto* partMgr = model->getGeoManager()->getGeoPartMgr()) {
                    if (GeoNeutralData::GN_Part* gnPart = partMgr->getPartPtrById(pid)) {
                        if (computeDiscretePartBBox(*gnPart, outCenter, outSpan))
                            return true;
                        if (allowOnDemandTessellate && geoEngine && gnPart->getShape() > 0) {
                            try {
                                EventDispatcher::mGeoTessellationRequest req;
                                req.partID = static_cast<uint64_t>(pid);
                                const auto tessRes = geoEngine->partTessellation(req);
                                if (tessRes.succeeded() && gnPart->getGeoDiscreteData().globalPoints.empty()
                                    && !tessRes.mesh.globalPoints.empty()) {
                                    gnPart->setGeoDiscreteData(tessRes.mesh);
                                }
                                if (computeDiscretePartBBox(*gnPart, outCenter, outSpan))
                                    return true;
                            } catch (...) {
                            }
                        }
                        if (geoEngine && gnPart->getShape() > 0) {
                            try {
                                const auto props = geoEngine->geoCalculate().calculatePartProperties(pid);
                                const QVector3D pSpan = props.boundingBox.second - props.boundingBox.first;
                                if (props.isValid && pSpan.lengthSquared() > 1e-10f
                                    && std::isfinite(pSpan.x()) && std::isfinite(pSpan.y()) && std::isfinite(pSpan.z())) {
                                    outCenter = 0.5f * (props.boundingBox.first + props.boundingBox.second);
                                    outSpan = QVector3D(std::abs(pSpan.x()), std::abs(pSpan.y()), std::abs(pSpan.z()));
                                    return true;
                                }
                            } catch (...) {
                            }
                        }
                        return false;
                    }
                }
            }
            if (geoEngine) {
                try {
                    const auto gbb = geoEngine->geoCalculate().getBoundingBox(pid);
                    const QVector3D gSpan = gbb.second - gbb.first;
                    if (gSpan.lengthSquared() > 1e-10f
                        && std::isfinite(gSpan.x()) && std::isfinite(gSpan.y()) && std::isfinite(gSpan.z())) {
                        outCenter = 0.5f * (gbb.first + gbb.second);
                        outSpan = QVector3D(std::abs(gSpan.x()), std::abs(gSpan.y()), std::abs(gSpan.z()));
                        return true;
                    }
                } catch (...) {
                }
            }
            return false;
        }

        struct StepLeafOccurrenceTransform
        {
            int occIndex = 0;
            QString occName;
            QString productName;
            Mat4d worldMatrix = identityMat4d();
        };

        QString decodeStepStringLiteral(const std::string& raw)
        {
            QString out;
            out.reserve(static_cast<int>(raw.size()));
            for (size_t i = 0; i < raw.size();) {
                if (i + 3 < raw.size() && raw[i] == '\\' && raw[i + 1] == 'X' && raw[i + 2] == '2' && raw[i + 3] == '\\') {
                    i += 4;
                    while (i + 3 < raw.size()) {
                        if (raw[i] == '\\' && raw[i + 1] == 'X' && raw[i + 2] == '0' && raw[i + 3] == '\\') {
                            i += 4;
                            break;
                        }
                        char hexBuf[5] = {raw[i], raw[i + 1], raw[i + 2], raw[i + 3], '\0'};
                        char* endPtr = nullptr;
                        const unsigned long code = std::strtoul(hexBuf, &endPtr, 16);
                        if (endPtr == hexBuf + 4) {
                            out.append(QChar(static_cast<ushort>(code)));
                            i += 4;
                        } else {
                            break;
                        }
                    }
                    continue;
                }
                if (raw[i] == '\'' && i + 1 < raw.size() && raw[i + 1] == '\'') {
                    out.append(QLatin1Char('\''));
                    i += 2;
                    continue;
                }
                out.append(QChar(static_cast<uchar>(raw[i])));
                ++i;
            }
            return out.trimmed();
        }

        void collectStepQuotedStrings(const char* s, std::vector<std::string>& outStrings, int maxCount = 4)
        {
            outStrings.clear();
            while (*s && static_cast<int>(outStrings.size()) < maxCount) {
                if (*s == '\'') {
                    ++s;
                    std::string cur;
                    while (*s) {
                        if (*s == '\'') {
                            if (*(s + 1) == '\'') {
                                cur.push_back('\'');
                                cur.push_back('\'');
                                s += 2;
                                continue;
                            }
                            ++s;
                            break;
                        }
                        cur.push_back(*s++);
                    }
                    outStrings.push_back(std::move(cur));
                } else {
                    ++s;
                }
            }
        }

        void collectStepEntityRefs(const char* s, std::vector<int>& outRefs, int maxCount = 8)
        {
            outRefs.clear();
            bool inQuote = false;
            while (*s && static_cast<int>(outRefs.size()) < maxCount) {
                if (*s == '\'') {
                    inQuote = !inQuote;
                    ++s;
                    continue;
                }
                if (!inQuote && *s == '#') {
                    ++s;
                    int val = 0;
                    bool hasDigit = false;
                    while (*s >= '0' && *s <= '9') {
                        val = val * 10 + (*s - '0');
                        hasDigit = true;
                        ++s;
                    }
                    if (hasDigit && val > 0)
                        outRefs.push_back(val);
                    continue;
                }
                ++s;
            }
        }

        bool parseStepVec3(const char* s, std::array<double, 3>& outVec)
        {
            bool inQuote = false;
            const char* lp = nullptr;
            for (const char* p = s; *p; ++p) {
                if (*p == '\'') {
                    inQuote = !inQuote;
                    continue;
                }
                if (!inQuote && *p == '(') {
                    const char* inner = p + 1;
                    while (*inner == ' ' || *inner == '\t' || *inner == '\r' || *inner == '\n')
                        ++inner;
                    if ((*inner >= '0' && *inner <= '9') || *inner == '-' || *inner == '+' || *inner == '.') {
                        lp = inner;
                        break;
                    }
                }
            }
            if (!lp)
                return false;
            char* end1 = nullptr;
            const double x = std::strtod(lp, &end1);
            if (end1 == lp) return false;
            while (*end1 == ' ' || *end1 == '\t' || *end1 == '\r' || *end1 == '\n' || *end1 == ',') ++end1;
            char* end2 = nullptr;
            const double y = std::strtod(end1, &end2);
            if (end2 == end1) return false;
            while (*end2 == ' ' || *end2 == '\t' || *end2 == '\r' || *end2 == '\n' || *end2 == ',') ++end2;
            char* end3 = nullptr;
            const double z = std::strtod(end2, &end3);
            if (end3 == end2) return false;
            outVec = {x, y, z};
            return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
        }

        bool extractStepAssemblyWorldTransforms(const QString& stepPath,
                                                QVector<StepLeafOccurrenceTransform>& outLeaves)
        {
            outLeaves.clear();
            QFile file(stepPath);
            if (!file.exists() || !file.open(QIODevice::ReadOnly))
                return false;

            struct Ax2Placement { int ptId = 0; int zDirId = 0; int xDirId = 0; };
            struct IdtPair { int ax1Id = 0; int ax2Id = 0; };
            struct RepRel { int rep1 = 0; int rep2 = 0; int idtId = 0; };
            struct NauoRec { int id = 0; QString occName; int parentPd = 0; int childPd = 0; };

            std::unordered_map<int, QString> products;
            std::unordered_map<int, int> pdfToProduct;
            std::unordered_map<int, int> pdToPdf;
            std::unordered_map<int, int> pdsToDef;
            std::unordered_map<int, int> pdsToRep;
            std::unordered_map<int, Ax2Placement> ax2Map;
            std::unordered_map<int, IdtPair> idtMap;
            std::unordered_map<int, RepRel> repRelMap;
            std::unordered_map<int, int> pdsToRepRel; // via CONTEXT_DEPENDENT_SHAPE_REPRESENTATION
            std::unordered_map<int, std::array<double, 3>> vec3Map;
            std::vector<NauoRec> nauoList;
            double unitScaleToMm = 1.0;
            bool unitDetected = false;

            auto parseAx2Args = [](const char* body, Ax2Placement& out) -> bool {
                const char* p = std::strchr(body, '(');
                if (!p) return false;
                ++p;
                bool inQ = false;
                // 跳过第1参 name
                while (*p) {
                    if (*p == '\'') inQ = !inQ;
                    else if (!inQ && *p == ',') { ++p; break; }
                    ++p;
                }
                auto readArgRef = [&](int& refOut) -> bool {
                    refOut = 0;
                    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
                    if (!*p || *p == ')') return false;
                    if (*p == '#') {
                        ++p;
                        while (*p >= '0' && *p <= '9') {
                            refOut = refOut * 10 + (*p - '0');
                            ++p;
                        }
                    } else {
                        while (*p && *p != ',' && *p != ')') ++p;
                    }
                    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
                    if (*p == ',') { ++p; return true; }
                    return false;
                };
                const bool more1 = readArgRef(out.ptId);
                if (more1) {
                    const bool more2 = readArgRef(out.zDirId);
                    if (more2)
                        readArgRef(out.xDirId);
                }
                return out.ptId > 0;
            };

            std::vector<std::string> tmpStrs;
            std::vector<int> tmpRefs;

            auto scanFile = [&](const std::unordered_set<int>* onlyVecIds) {
                file.seek(0);
                constexpr qint64 kChunkSize = 4 * 1024 * 1024;
                QByteArray chunk;
                chunk.resize(static_cast<int>(kChunkSize));
                std::string stmt;
                stmt.reserve(1024);
                bool inQuote = false;
                bool collecting = false;

                while (!file.atEnd()) {
                    const qint64 nRead = file.read(chunk.data(), kChunkSize);
                    if (nRead <= 0)
                        break;
                    const char* data = chunk.constData();
                    for (qint64 i = 0; i < nRead; ++i) {
                        const char c = data[i];
                        if (!collecting) {
                            if (c == '#') {
                                collecting = true;
                                inQuote = false;
                                stmt.clear();
                                stmt.push_back('#');
                            }
                            continue;
                        }
                        if (c == '\'')
                            inQuote = !inQuote;
                        if (!inQuote && c == ';') {
                            collecting = false;
                            // 解析 #id = body
                            const char* sp = stmt.c_str() + 1;
                            int entId = 0;
                            while (*sp >= '0' && *sp <= '9') {
                                entId = entId * 10 + (*sp - '0');
                                ++sp;
                            }
                            while (*sp == ' ' || *sp == '\t' || *sp == '\r' || *sp == '\n') ++sp;
                            if (entId <= 0 || *sp != '=')
                                continue;
                            ++sp;
                            while (*sp == ' ' || *sp == '\t' || *sp == '\r' || *sp == '\n') ++sp;

                            if (onlyVecIds) {
                                if (onlyVecIds->count(entId)) {
                                    if (std::strncmp(sp, "CARTESIAN_POINT", 15) == 0 || std::strncmp(sp, "DIRECTION", 9) == 0) {
                                        std::array<double, 3> v{};
                                        if (parseStepVec3(sp, v))
                                            vec3Map[entId] = v;
                                        if (vec3Map.size() >= onlyVecIds->size())
                                            return;
                                    }
                                }
                                continue;
                            }

                            const char lead = *sp;
                            if (lead == 'C') {
                                if (entId <= 8192 && std::strncmp(sp, "CARTESIAN_POINT", 15) == 0) {
                                    std::array<double, 3> v{};
                                    if (parseStepVec3(sp, v))
                                        vec3Map[entId] = v;
                                } else if (std::strncmp(sp, "CONTEXT_DEPENDENT_SHAPE_REPRESENTATION", 38) == 0) {
                                    collectStepEntityRefs(sp + 38, tmpRefs, 2);
                                    if (tmpRefs.size() >= 2)
                                        pdsToRepRel[tmpRefs[1]] = tmpRefs[0];
                                } else if (!unitDetected && std::strncmp(sp, "CONVERSION_BASED_UNIT", 21) == 0) {
                                    if (std::strstr(sp, "INCH") || std::strstr(sp, "inch")) {
                                        unitScaleToMm = 25.4;
                                        unitDetected = true;
                                    } else if (std::strstr(sp, "FOOT") || std::strstr(sp, "foot")) {
                                        unitScaleToMm = 304.8;
                                        unitDetected = true;
                                    }
                                }
                            } else if (lead == 'D') {
                                if (entId <= 8192 && std::strncmp(sp, "DIRECTION", 9) == 0) {
                                    std::array<double, 3> v{};
                                    if (parseStepVec3(sp, v))
                                        vec3Map[entId] = v;
                                }
                            } else if (lead == 'A') {
                                if (std::strncmp(sp, "AXIS2_PLACEMENT_3D", 18) == 0) {
                                    Ax2Placement ax;
                                    if (parseAx2Args(sp + 18, ax))
                                        ax2Map[entId] = ax;
                                }
                            } else if (lead == 'I') {
                                if (std::strncmp(sp, "ITEM_DEFINED_TRANSFORMATION", 27) == 0) {
                                    collectStepEntityRefs(sp + 27, tmpRefs, 2);
                                    if (tmpRefs.size() >= 2)
                                        idtMap[entId] = {tmpRefs[0], tmpRefs[1]};
                                }
                            } else if (lead == 'N') {
                                if (std::strncmp(sp, "NEXT_ASSEMBLY_USAGE_OCCURRENCE", 30) == 0) {
                                    collectStepQuotedStrings(sp + 30, tmpStrs, 2);
                                    collectStepEntityRefs(sp + 30, tmpRefs, 2);
                                    if (tmpRefs.size() >= 2) {
                                        QString nm = tmpStrs.size() >= 2 ? decodeStepStringLiteral(tmpStrs[1]) : QString();
                                        if (nm.isEmpty() && !tmpStrs.empty())
                                            nm = decodeStepStringLiteral(tmpStrs[0]);
                                        nauoList.push_back({entId, nm, tmpRefs[0], tmpRefs[1]});
                                    }
                                }
                            } else if (lead == 'P') {
                                if (std::strncmp(sp, "PRODUCT_DEFINITION_SHAPE", 24) == 0) {
                                    collectStepEntityRefs(sp + 24, tmpRefs, 1);
                                    if (!tmpRefs.empty())
                                        pdsToDef[entId] = tmpRefs[0];
                                } else if (std::strncmp(sp, "PRODUCT_DEFINITION_FORMATION", 28) == 0) {
                                    collectStepEntityRefs(sp + 28, tmpRefs, 1);
                                    if (!tmpRefs.empty())
                                        pdfToProduct[entId] = tmpRefs[0];
                                } else if (std::strncmp(sp, "PRODUCT_DEFINITION(", 19) == 0
                                           || std::strncmp(sp, "PRODUCT_DEFINITION ", 19) == 0) {
                                    collectStepEntityRefs(sp + 18, tmpRefs, 1);
                                    if (!tmpRefs.empty())
                                        pdToPdf[entId] = tmpRefs[0];
                                } else if (std::strncmp(sp, "PRODUCT(", 8) == 0
                                           || std::strncmp(sp, "PRODUCT ", 8) == 0) {
                                    collectStepQuotedStrings(sp + 7, tmpStrs, 2);
                                    QString nm = tmpStrs.size() >= 2 ? decodeStepStringLiteral(tmpStrs[1]) : QString();
                                    if (nm.isEmpty() && !tmpStrs.empty())
                                        nm = decodeStepStringLiteral(tmpStrs[0]);
                                    products[entId] = nm;
                                }
                            } else if (lead == 'S') {
                                if (std::strncmp(sp, "SHAPE_DEFINITION_REPRESENTATION", 31) == 0) {
                                    collectStepEntityRefs(sp + 31, tmpRefs, 2);
                                    if (tmpRefs.size() >= 2)
                                        pdsToRep[tmpRefs[0]] = tmpRefs[1];
                                }
                            } else if (lead == '(') {
                                const char* rr = std::strstr(sp, "REPRESENTATION_RELATIONSHIP(");
                                if (!rr)
                                    rr = std::strstr(sp, "REPRESENTATION_RELATIONSHIP ");
                                const char* rrt = std::strstr(sp, "REPRESENTATION_RELATIONSHIP_WITH_TRANSFORMATION");
                                if (rr && rrt) {
                                    collectStepEntityRefs(rr + 27, tmpRefs, 2);
                                    if (tmpRefs.size() >= 2) {
                                        const int r1 = tmpRefs[0];
                                        const int r2 = tmpRefs[1];
                                        collectStepEntityRefs(rrt + 47, tmpRefs, 1);
                                        if (!tmpRefs.empty())
                                            repRelMap[entId] = {r1, r2, tmpRefs[0]};
                                    }
                                } else if (!unitDetected && std::strstr(sp, "LENGTH_UNIT") && std::strstr(sp, "SI_UNIT")) {
                                    if (std::strstr(sp, ".MILLI."))
                                        unitScaleToMm = 1.0;
                                    else if (std::strstr(sp, ".CENTI."))
                                        unitScaleToMm = 10.0;
                                    else if (std::strstr(sp, ".DECI."))
                                        unitScaleToMm = 100.0;
                                    else if (std::strstr(sp, ".METRE."))
                                        unitScaleToMm = 1000.0;
                                    unitDetected = true;
                                }
                            }
                            continue;
                        }
                        if (stmt.size() < 65536)
                            stmt.push_back(c);
                    }
                }
            };

            scanFile(nullptr);
            if (nauoList.empty() || idtMap.empty())
                return false;

            // 收集所有装配定位 AXIS2_PLACEMENT_3D 引用的点/方向实体 ID；若超出前 8192 号则补扫一次
            std::unordered_set<int> missingVecIds;
            for (const auto& kv : idtMap) {
                for (int axId : {kv.second.ax1Id, kv.second.ax2Id}) {
                    auto axIt = ax2Map.find(axId);
                    if (axIt == ax2Map.end())
                        continue;
                    for (int vid : {axIt->second.ptId, axIt->second.zDirId, axIt->second.xDirId}) {
                        if (vid > 0 && vec3Map.find(vid) == vec3Map.end())
                            missingVecIds.insert(vid);
                    }
                }
            }
            if (!missingVecIds.empty())
                scanFile(&missingVecIds);

            // 反查 PD -> 代表几何 Representation，以及 NAUO -> RepRel
            std::unordered_map<int, int> pdToRep;
            std::unordered_map<int, int> nauoToPds;
            for (const auto& kv : pdsToDef) {
                const int pdsId = kv.first;
                const int defId = kv.second;
                auto repIt = pdsToRep.find(pdsId);
                if (repIt != pdsToRep.end())
                    pdToRep[defId] = repIt->second;
                nauoToPds[defId] = pdsId;
            }

            auto buildAx2Mat = [&](int axId) -> Mat4d {
                auto axIt = ax2Map.find(axId);
                if (axIt == ax2Map.end())
                    return identityMat4d();
                const auto ptIt = vec3Map.find(axIt->second.ptId);
                const std::array<double, 3> o = (ptIt != vec3Map.end()) ? ptIt->second : std::array<double, 3>{0.0, 0.0, 0.0};

                QVector3D zAxis(0.0f, 0.0f, 1.0f);
                if (axIt->second.zDirId > 0) {
                    auto zIt = vec3Map.find(axIt->second.zDirId);
                    if (zIt != vec3Map.end()) {
                        const double zn = std::sqrt(zIt->second[0] * zIt->second[0]
                                                  + zIt->second[1] * zIt->second[1]
                                                  + zIt->second[2] * zIt->second[2]);
                        if (zn > 1e-12)
                            zAxis = QVector3D(float(zIt->second[0] / zn), float(zIt->second[1] / zn), float(zIt->second[2] / zn));
                    }
                }

                // 严格双精度正交标架构造（与 OpenCASCADE gp_Ax3 对齐）
                double zx = 0.0, zy = 0.0, zz = 1.0;
                if (axIt->second.zDirId > 0) {
                    auto zIt = vec3Map.find(axIt->second.zDirId);
                    if (zIt != vec3Map.end()) {
                        const double zn = std::sqrt(zIt->second[0] * zIt->second[0]
                                                  + zIt->second[1] * zIt->second[1]
                                                  + zIt->second[2] * zIt->second[2]);
                        if (zn > 1e-12) {
                            zx = zIt->second[0] / zn;
                            zy = zIt->second[1] / zn;
                            zz = zIt->second[2] / zn;
                        }
                    }
                }
                double rx = 1.0, ry = 0.0, rz = 0.0;
                bool hasExplicitX = false;
                if (axIt->second.xDirId > 0) {
                    auto xIt = vec3Map.find(axIt->second.xDirId);
                    if (xIt != vec3Map.end()) {
                        rx = xIt->second[0]; ry = xIt->second[1]; rz = xIt->second[2];
                        hasExplicitX = true;
                    }
                }
                if (!hasExplicitX && std::abs(zx) > 0.999999) {
                    rx = 0.0; ry = 0.0; rz = 1.0;
                }
                const double dotXZ = rx * zx + ry * zy + rz * zz;
                double xx = rx - dotXZ * zx;
                double xy = ry - dotXZ * zy;
                double xz = rz - dotXZ * zz;
                double xn = std::sqrt(xx * xx + xy * xy + xz * xz);
                if (xn <= 1e-12) {
                    rx = (std::abs(zx) < 0.9) ? 1.0 : 0.0;
                    ry = (std::abs(zx) < 0.9) ? 0.0 : 1.0;
                    rz = 0.0;
                    const double d2 = rx * zx + ry * zy + rz * zz;
                    xx = rx - d2 * zx; xy = ry - d2 * zy; xz = rz - d2 * zz;
                    xn = std::sqrt(xx * xx + xy * xy + xz * xz);
                }
                if (xn > 1e-12) {
                    xx /= xn; xy /= xn; xz /= xn;
                } else {
                    xx = 1.0; xy = 0.0; xz = 0.0;
                }
                // Y = Z x X
                const double yx = zy * xz - zz * xy;
                const double yy = zz * xx - zx * xz;
                const double yz = zx * xy - zy * xx;
                (void)zAxis;

                return {xx, yx, zx, o[0] * unitScaleToMm,
                        xy, yy, zy, o[1] * unitScaleToMm,
                        xz, yz, zz, o[2] * unitScaleToMm,
                        0.0, 0.0, 0.0, 1.0};
            };

            auto productNameOfPd = [&](int pdId) -> QString {
                auto pdfIt = pdToPdf.find(pdId);
                if (pdfIt == pdToPdf.end()) return {};
                auto pIt = pdfToProduct.find(pdfIt->second);
                if (pIt == pdfToProduct.end()) return {};
                auto nIt = products.find(pIt->second);
                return nIt != products.end() ? nIt->second : QString();
            };

            std::unordered_map<int, std::vector<size_t>> childrenByPd;
            std::unordered_set<int> allChildPds;
            std::vector<int> parentPdOrder;
            std::unordered_set<int> seenParentPd;
            for (size_t idx = 0; idx < nauoList.size(); ++idx) {
                const auto& n = nauoList[idx];
                childrenByPd[n.parentPd].push_back(idx);
                allChildPds.insert(n.childPd);
                if (seenParentPd.insert(n.parentPd).second)
                    parentPdOrder.push_back(n.parentPd);
            }

            std::vector<int> rootPds;
            for (int pd : parentPdOrder) {
                if (!allChildPds.count(pd))
                    rootPds.push_back(pd);
            }
            if (rootPds.empty() && !parentPdOrder.empty())
                rootPds.push_back(parentPdOrder.front());

            int nextLeafIndex = 0;
            std::function<void(int, const Mat4d&, int)> traverseAsm = [&](int pdId, const Mat4d& parentWorld, int depth) {
                if (depth > 32)
                    return;
                auto chIt = childrenByPd.find(pdId);
                if (chIt == childrenByPd.end())
                    return;
                for (size_t nauoIdx : chIt->second) {
                    const auto& n = nauoList[nauoIdx];
                    Mat4d localMat = identityMat4d();
                    auto pdsIt = nauoToPds.find(n.id);
                    if (pdsIt != nauoToPds.end()) {
                        auto rrIdIt = pdsToRepRel.find(pdsIt->second);
                        if (rrIdIt != pdsToRepRel.end()) {
                            auto rrIt = repRelMap.find(rrIdIt->second);
                            if (rrIt != repRelMap.end()) {
                                auto idtIt = idtMap.find(rrIt->second.idtId);
                                if (idtIt != idtMap.end()) {
                                    const Mat4d m1 = buildAx2Mat(idtIt->second.ax1Id);
                                    const Mat4d m2 = buildAx2Mat(idtIt->second.ax2Id);
                                    const int parentRep = pdToRep.count(n.parentPd) ? pdToRep[n.parentPd] : 0;
                                    const int childRep = pdToRep.count(n.childPd) ? pdToRep[n.childPd] : 0;
                                    if (parentRep > 0 && rrIt->second.rep1 == parentRep && rrIt->second.rep2 == childRep)
                                        localMat = mulMat4d(m1, invertRigidOrAffineMat4d(m2));
                                    else
                                        localMat = mulMat4d(m2, invertRigidOrAffineMat4d(m1));
                                }
                            }
                        }
                    }
                    const Mat4d worldMat = mulMat4d(parentWorld, localMat);
                    if (childrenByPd.find(n.childPd) != childrenByPd.end()) {
                        traverseAsm(n.childPd, worldMat, depth + 1);
                    } else {
                        StepLeafOccurrenceTransform leaf;
                        leaf.occIndex = nextLeafIndex++;
                        leaf.occName = n.occName.trimmed();
                        leaf.productName = productNameOfPd(n.childPd).trimmed();
                        if (leaf.occName.isEmpty())
                            leaf.occName = leaf.productName;
                        leaf.worldMatrix = worldMat;
                        outLeaves.append(leaf);
                    }
                }
            };

            for (int rPd : rootPds)
                traverseAsm(rPd, identityMat4d(), 0);
            return !outLeaves.isEmpty();
        }

        int namedIndex(const QJsonValue& value, const QStringList& names)
        {
            if (value.isUndefined())
                return 0;
            const int i = names.indexOf(value.toString());
            return i >= 0 ? i : 0;
        }

        QVector<QPair<QString, QString>> readPortPairs(const QJsonValue& value)
        {
            QVector<QPair<QString, QString>> out;
            for (const auto& item : value.toArray()) {
                const auto p = item.toObject();
                out.append({p.value("portName").toString(), p.value("motionPort").toString()});
            }
            return out;
        }

        QJsonArray writePortPairs(const QVector<QPair<QString, QString>>& ports)
        {
            QJsonArray out;
            for (const auto& port : ports)
                out.append(QJsonObject{{"portName", port.first}, {"motionPort", port.second}});
            return out;
        }

        QVector<mMotionElectroExport::PortConfig> readExportPorts(const QJsonValue& value)
        {
            QVector<mMotionElectroExport::PortConfig> out;
            for (const auto& item : value.toArray()) {
                const auto p = item.toObject();
                out.append({p.value("portName").toString(), p.value("order").toInt(),
                            p.value("scale").toDouble(1.0), p.value("offset").toDouble(),
                            p.value("unit").toString()});
            }
            return out;
        }

        QJsonArray writeExportPorts(const QVector<mMotionElectroExport::PortConfig>& ports)
        {
            QJsonArray out;
            for (const auto& p : ports) {
                out.append(QJsonObject{{"portName", p.portName}, {"order", p.order},
                                       {"scale", p.scale}, {"offset", p.offset}, {"unit", p.unit}});
            }
            return out;
        }

        template<class T>
        QVector<T> readValues(const QJsonValue& value)
        {
            QVector<T> out;
            for (const auto& item : value.toArray()) {
                if constexpr (std::is_same_v<T, QString>)
                    out.append(item.toString());
                else
                    out.append(item.toInt());
            }
            return out;
        }

        template<class T>
        QJsonArray writeValues(const QVector<T>& value)
        {
            QJsonArray out;
            for (const auto& item : value)
                out.append(item);
            return out;
        }

        void loadExtraManagers(const QJsonObject& data, MotionModelRecord& rec)
        {
            for (const auto& item : data.value("electroImports").toArray()) {
                const auto row = item.toObject();
                const int id = row.value("id").toInt(-1);
                if (id < 0) continue;
                auto p = std::make_unique<mMotionElectroImport>(id, row.value("name").toString());
                p->setCoSimType(CoSimType(namedIndex(row.value("coSimType"), kCoSimNames)));
                p->setPlatform(row.value("platform").toString());
                p->setModelFile(row.value("modelFile").toString());
                p->setHeaderFile(row.value("headerFile").toString());
                p->setInputPorts(readPortPairs(row.value("inputPorts")));
                p->setOutputPorts(readPortPairs(row.value("outputPorts")));
                rec.electroImports.addData(p.release());
            }
            for (const auto& item : data.value("electroExports").toArray()) {
                const auto row = item.toObject();
                const int id = row.value("id").toInt(-1);
                if (id < 0) continue;
                auto p = std::make_unique<mMotionElectroExport>(id, row.value("name").toString());
                p->setExportType(ExportType(namedIndex(row.value("exportType"), kExportNames)));
                p->setPortListFile(row.value("portListFile").toString());
                p->setInputPorts(readExportPorts(row.value("inputPorts")));
                p->setOutputPorts(readExportPorts(row.value("outputPorts")));
                rec.electroExports.addData(p.release());
            }
            for (const auto& item : data.value("hydraulics").toArray()) {
                const auto row = item.toObject();
                const int id = row.value("id").toInt(-1);
                if (id < 0) continue;
                auto p = std::make_unique<mMotionHydraulic>(id, row.value("name").toString());
                p->setHydraulicType(HydraulicType(namedIndex(row.value("hydraulicType"), kHydraulicNames)));
                p->setModelFile(row.value("modelFile").toString());
                p->setFluidDensity(row.value("fluidDensity").toDouble(p->getFluidDensity()));
                p->setFluidViscosity(row.value("fluidViscosity").toDouble(p->getFluidViscosity()));
                p->setBulkModulus(row.value("bulkModulus").toDouble(p->getBulkModulus()));
                QVector<mMotionHydraulic::PortInfo> ports;
                for (const auto& v : row.value("ports").toArray()) {
                    const auto r = v.toObject();
                    ports.append({r.value("portName").toString(), r.value("diameter").toDouble(10.0), r.value("length").toDouble(100.0)});
                }
                QVector<mMotionHydraulic::PipeInfo> pipes;
                for (const auto& v : row.value("pipes").toArray()) {
                    const auto r = v.toObject();
                    pipes.append({r.value("pipeName").toString(), r.value("diameter").toDouble(10.0), r.value("length").toDouble(100.0)});
                }
                p->setPorts(ports);
                p->setPipes(pipes);
                rec.hydraulics.addData(p.release());
            }
            for (const auto& item : data.value("rlTasks").toArray()) {
                const auto row = item.toObject();
                const int id = row.value("id").toInt(-1);
                if (id < 0) continue;
                auto p = std::make_unique<mMotionRL>(id, row.value("name").toString());
                p->setAlgorithm(RLAlgorithm(namedIndex(row.value("algorithm"), kAlgorithmNames)));
                p->setEnvType(RLEnvType(namedIndex(row.value("environmentType"), kEnvironmentNames)));
                p->setStateSpace(readValues<QString>(row.value("stateSpace")));
                p->setActionSpace(readValues<QString>(row.value("actionSpace")));
                p->setHiddenLayers(readValues<int>(row.value("hiddenLayers")));
                p->setLearningRate(row.value("learningRate").toDouble(p->getLearningRate()));
                p->setDiscountFactor(row.value("discountFactor").toDouble(p->getDiscountFactor()));
                p->setMaxEpisodes(row.value("maxEpisodes").toInt(p->getMaxEpisodes()));
                p->setMaxSteps(row.value("maxSteps").toInt(p->getMaxSteps()));
                p->setDatasetPath(row.value("datasetPath").toString());
                p->setModelSavePath(row.value("modelSavePath").toString());
                rec.rls.addData(p.release());
            }
        }

        void saveExtraManagers(QJsonObject& data, MotionModelRecord& rec)
        {
            QJsonArray imports, exports, hydraulics, tasks;
            for (int id : rec.electroImports.getAllIDs()) {
                const auto* p = rec.electroImports.getData(id);
                if (!p) continue;
                imports.append(QJsonObject{
                    {"id", id}, {"name", p->getName()},
                    {"coSimType", kCoSimNames.value(int(p->getCoSimType()))},
                    {"platform", p->getPlatform()}, {"modelFile", p->getModelFile()},
                    {"headerFile", p->getHeaderFile()},
                    {"inputPorts", writePortPairs(p->getInputPorts())},
                    {"outputPorts", writePortPairs(p->getOutputPorts())}});
            }
            for (int id : rec.electroExports.getAllIDs()) {
                const auto* p = rec.electroExports.getData(id);
                if (!p) continue;
                exports.append(QJsonObject{
                    {"id", id}, {"name", p->getName()},
                    {"exportType", kExportNames.value(int(p->getExportType()))},
                    {"portListFile", p->getPortListFile()},
                    {"inputPorts", writeExportPorts(p->getInputPorts())},
                    {"outputPorts", writeExportPorts(p->getOutputPorts())}});
            }
            for (int id : rec.hydraulics.getAllIDs()) {
                const auto* p = rec.hydraulics.getData(id);
                if (!p) continue;
                QJsonArray ports, pipes;
                for (const auto& r : p->getPorts())
                    ports.append(QJsonObject{{"portName", r.portName}, {"diameter", r.diameter}, {"length", r.length}});
                for (const auto& r : p->getPipes())
                    pipes.append(QJsonObject{{"pipeName", r.pipeName}, {"diameter", r.diameter}, {"length", r.length}});
                hydraulics.append(QJsonObject{
                    {"id", id}, {"name", p->getName()},
                    {"hydraulicType", kHydraulicNames.value(int(p->getHydraulicType()))},
                    {"modelFile", p->getModelFile()},
                    {"fluidDensity", p->getFluidDensity()},
                    {"fluidViscosity", p->getFluidViscosity()},
                    {"bulkModulus", p->getBulkModulus()},
                    {"ports", ports}, {"pipes", pipes}});
            }
            for (int id : rec.rls.getAllIDs()) {
                const auto* p = rec.rls.getData(id);
                if (!p) continue;
                tasks.append(QJsonObject{
                    {"id", id}, {"name", p->getName()},
                    {"algorithm", kAlgorithmNames.value(int(p->getAlgorithm()))},
                    {"environmentType", kEnvironmentNames.value(int(p->getEnvType()))},
                    {"stateSpace", writeValues(p->getStateSpace())},
                    {"actionSpace", writeValues(p->getActionSpace())},
                    {"hiddenLayers", writeValues(p->getHiddenLayers())},
                    {"learningRate", p->getLearningRate()},
                    {"discountFactor", p->getDiscountFactor()},
                    {"maxEpisodes", p->getMaxEpisodes()},
                    {"maxSteps", p->getMaxSteps()},
                    {"datasetPath", p->getDatasetPath()},
                    {"modelSavePath", p->getModelSavePath()}});
            }
            data.insert("electroImports", imports);
            data.insert("electroExports", exports);
            data.insert("hydraulics", hydraulics);
            data.insert("rlTasks", tasks);
        }

        QJsonObject byId(const QJsonArray& rows, int id)
        {
            for (const auto& value : rows)
                if (value.toObject().value("id").toInt(-1) == id)
                    return value.toObject();
            return {};
        }

        QJsonObject exportTypedManagersToJson(ModelData::mModelData* model, MotionModelRecord& rec)
        {
            MechIOFile::mOMotionJsonFile codec({}, model);
            QJsonObject data;
            if (model) {
                QJsonArray rows;
                auto& matMgr = model->getManager<MaterialData::mMaterialManager>(Physical_Material);
                for (int id : matMgr.getAllMatID()) {
                    if (auto mat = matMgr.getMaterialData(id))
                        rows.append(writeBaseMaterial(*mat));
                }
                data.insert("materials", rows);
            }
            saveExtraManagers(data, rec);
            {
                QJsonArray rows;
                for (int id : rec.bodies.getAllIDs())
                    if (auto* p = rec.bodies.getData(id)) rows.append(codec.bodyToJson(p));
                data.insert("bodies", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.joints.getAllIDs())
                    if (auto* p = rec.joints.getData(id)) rows.append(codec.jointToJson(p));
                data.insert("joints", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.couplings.getAllIDs())
                    if (auto* p = rec.couplings.getData(id)) rows.append(codec.couplingToJson(p));
                data.insert("couplings", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.springs.getAllIDs())
                    if (auto* p = rec.springs.getData(id)) rows.append(codec.springToJson(p));
                data.insert("springs", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.drives.getAllIDs())
                    if (auto* p = rec.drives.getData(id)) rows.append(codec.driveToJson(p));
                data.insert("drives", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.markers.getAllIDs())
                    if (auto* p = rec.markers.getData(id)) rows.append(codec.markerToJson(p));
                data.insert("markers", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.contacts.getAllIDs())
                    if (auto* p = rec.contacts.getData(id)) rows.append(codec.contactToJson(p));
                data.insert("contacts", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.sensors.getAllIDs())
                    if (auto* p = rec.sensors.getData(id)) rows.append(codec.sensorToJson(p));
                data.insert("sensors", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.controllers.getAllIDs())
                    if (auto* p = rec.controllers.getData(id)) rows.append(codec.controllerToJson(p));
                data.insert("controllers", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.controlInputs.getAllIDs())
                    if (auto* p = rec.controlInputs.getData(id)) rows.append(codec.controlInputToJson(p));
                data.insert("controlInputs", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.autoFlexes.getAllIDs()) {
                    auto* p = rec.autoFlexes.getData(id);
                    if (!p) continue;
                    auto row = codec.autoFlexToJson(p);
                    if (model) {
                        if (auto mat = model->getManager<MaterialData::mMaterialManager>(Physical_Material).getMaterialData(p->getMaterialId()))
                            row.insert("material", writeBaseMaterial(*mat));
                    }
                    rows.append(row);
                }
                data.insert("autoFlexBodies", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.scenarios.getAllIDs())
                    if (auto* p = rec.scenarios.getData(id)) rows.append(codec.scenarioToJson(p));
                data.insert("scenarios", rows);
            }
            {
                QJsonArray vectors, scalars, torques, threeForces, threeTorques;
                for (int id : rec.forceElements.getAllIDs()) {
                    auto* value = rec.forceElements.getData(id);
                    if (auto* item = dynamic_cast<mMotionVectorForce*>(value)) vectors.append(codec.vectorForceToJson(item));
                    else if (auto* item = dynamic_cast<mMotionScalarForce*>(value)) scalars.append(codec.scalarForceToJson(item));
                    else if (auto* item = dynamic_cast<mMotionScalarTorque*>(value)) torques.append(codec.scalarTorqueToJson(item));
                    else if (auto* item = dynamic_cast<mMotionThreePointForce*>(value)) threeForces.append(codec.threePointForceToJson(item));
                    else if (auto* item = dynamic_cast<mMotionThreePointTorque*>(value)) threeTorques.append(codec.threePointTorqueToJson(item));
                }
                data.insert("vectorForces", vectors);
                data.insert("scalarForces", scalars);
                data.insert("scalarTorques", torques);
                data.insert("threePointForces", threeForces);
                data.insert("threePointTorques", threeTorques);
            }
            return data;
        }
    }

    std::shared_ptr<MaterialData::mMaterialBase> readBaseMaterial(const QJsonObject& object, int id)
    {
        const QString name = object.value("name").toString().isEmpty()
            ? QStringLiteral("材料_%1").arg(id)
            : object.value("name").toString();
        auto material = std::make_shared<MaterialData::mMaterialBase>(id, LinearElastic_Isotropic, name);
        for (const auto& value : object.value("legacyProperties").toArray()) {
            const auto prop = value.toObject();
            material->addProperty(static_cast<MaterialType>(prop.value("category").toInt(int(LinearElastic_Isotropic))),
                                  static_cast<MaterialPropType>(prop.value("property").toInt()),
                                  prop.value("value").toVariant());
        }
        const std::pair<const char*, MaterialPropType> fields[] = {
            {"youngModulus", MatProp_YoungsModulus},
            {"poissonRatio", MatProp_Botson},
            {"density", MatProp_Density}
        };
        for (const auto& field : fields) {
            if (object.contains(field.first))
                material->addProperty(LinearElastic_Isotropic, field.second, object.value(field.first).toVariant());
        }
        return material;
    }

    QJsonObject writeBaseMaterial(MaterialData::mMaterialBase& material)
    {
        QJsonObject result;
        result.insert("id", material.getMaterialId());
        result.insert("name", material.getMaterialName());
        const auto all = material.getAllProps();
        QList<MaterialType> categories = all.keys();
        std::sort(categories.begin(), categories.end());
        const std::pair<const char*, MaterialPropType> fields[] = {
            {"youngModulus", MatProp_YoungsModulus},
            {"poissonRatio", MatProp_Botson},
            {"density", MatProp_Density}
        };
        for (const auto& field : fields) {
            QVariant value = all.value(LinearElastic_Isotropic).value(field.second);
            if (!value.isValid()) {
                for (auto category : categories) {
                    if (all.value(category).contains(field.second)) {
                        value = all.value(category).value(field.second);
                        break;
                    }
                }
            }
            if (value.isValid())
                result.insert(field.first, QJsonValue::fromVariant(value));
        }
        return result;
    }

    QJsonValue applyJsonFieldChanges(const QJsonValue& before, const QJsonValue& after, const QJsonValue& original)
    {
        if (before == after)
            return original.isUndefined() ? after : original;
        if (before.isObject() && after.isObject()) {
            auto result = original.isObject() ? original.toObject() : before.toObject();
            const auto a = before.toObject(), b = after.toObject();
            for (auto it = a.begin(); it != a.end(); ++it)
                if (!b.contains(it.key()))
                    result.remove(it.key());
            for (auto it = b.begin(); it != b.end(); ++it)
                if (a.value(it.key()) != it.value())
                    result.insert(it.key(), applyJsonFieldChanges(a.value(it.key()), it.value(), result.value(it.key())));
            return result;
        }
        if (before.isArray() && after.isArray()) {
            const auto a = before.toArray(), b = after.toArray(), source = original.toArray();
            for (const auto* key : {"id", "requestId"}) {
                const auto keyed = [key](const QJsonArray& rows) {
                    QSet<int> ids;
                    for (const auto& value : rows) {
                        const auto row = value.toObject();
                        const auto id = row.value(key);
                        if (!value.isObject() || !id.isDouble() || ids.contains(id.toInt()))
                            return false;
                        ids.insert(id.toInt());
                    }
                    return true;
                };
                if (a.isEmpty() || !keyed(a) || !keyed(b) || !keyed(source))
                    continue;
                const auto find = [key](const QJsonArray& rows, int id) -> QJsonValue {
                    for (const auto& value : rows)
                        if (value.toObject().value(key).toInt() == id)
                            return value;
                    return QJsonValue(QJsonValue::Undefined);
                };
                QJsonArray result;
                for (const auto& value : b) {
                    const int id = value.toObject().value(key).toInt();
                    result.append(applyJsonFieldChanges(find(a, id), value, find(source, id)));
                }
                return result;
            }
        }
        return after;
    }

    void syncRecordToDocument(ModelData::mModelData* model, MotionModelRecord& rec)
    {
        if (!model)
            return;
        const QJsonObject current = exportTypedManagersToJson(model, rec);
        if (!rec.extDoc.root.contains("formatVersion"))
            rec.extDoc.root.insert("formatVersion", 1);

        QJsonObject data = rec.extDoc.root.value("motionData").toObject();
        for (auto collection = current.begin(); collection != current.end(); ++collection) {
            const QString key = collection.key();
            const auto before = rec.jsonBaseline.value(key).toArray();
            const auto after = collection.value().toArray();
            if (!rec.jsonBaseline.isEmpty() && before == after && data.contains(key))
                continue;

            const auto originals = data.value(key).toArray();
            QJsonArray mergedRows;
            QSet<int> written;
            for (const auto& value : originals) {
                const auto original = value.toObject();
                const int id = original.value("id").toInt(-1);
                const auto oldRow = byId(before, id);
                const auto newRow = byId(after, id);
                if (newRow.isEmpty()) {
                    if (oldRow.isEmpty())
                        mergedRows.append(original); // 保留扩展侧独有条目
                    else if (key == "bodies")
                        rec.extDoc.bodyPartBindings.remove(id);
                    continue;
                }
                auto merged = applyJsonFieldChanges(oldRow, newRow, original).toObject();
                if (key == "bodies" && !newRow.value("isCustomMassProps").toBool()
                    && !oldRow.isEmpty()
                    && (oldRow.value("inertia") != newRow.value("inertia") || oldRow.value("mass") != newRow.value("mass"))) {
                    merged.insert("inertiaConvention", "tensor");
                }
                mergedRows.append(merged);
                written.insert(id);
            }
            for (const auto& value : after) {
                auto row = value.toObject();
                const int id = row.value("id").toInt(-1);
                if (written.contains(id))
                    continue;
                if (key == "bodies" && !row.value("isCustomMassProps").toBool() && !row.contains("inertiaConvention"))
                    row.insert("inertiaConvention", "auto");
                mergedRows.append(row);
            }
            data.insert(key, mergedRows);
        }

        // 同步 bodyPartBindings 及面向未来装配树升级的多锚点几何指纹（名称 + 叶节点名 + 体积 + 质心）
        rec.extDoc.bodyPartBindings.clear();
        QSet<int> allBoundPartIds;
        for (int bodyId : rec.bodies.getAllIDs()) {
            QVector<int> parts;
            for (int pid : rec.relationMap.getSet(Physical_MotionBody, bodyId, Physical_Part, MapRelation_None)) {
                parts.append(pid);
                if (pid > 0)
                    allBoundPartIds.insert(pid);
            }
            if (!parts.isEmpty())
                rec.extDoc.bodyPartBindings.insert(bodyId, parts);
        }

        if (model && !allBoundPartIds.isEmpty() && allBoundPartIds.size() <= 256) {
            GeoServer::mGeoEngineHandle* geoEngine =
                model->getGeoEngineDataMgr() ? &model->getGeoEngineDataMgr()->engine() : nullptr;
            const QJsonObject prevSigMap = data.value(QStringLiteral("assemblyBindingSignatures")).toObject();

            // 快速路径：若所有绑定关系、零件名及缓存包围盒均未变化，直接复用已有签名，
            // 避免切换树节点时反复遍历整台装配体数十万离散顶点或触发同步按需离散。
            bool canReusePrevSigs = (!prevSigMap.isEmpty() && prevSigMap.size() == rec.extDoc.bodyPartBindings.size());
            if (canReusePrevSigs) {
                for (auto it = rec.extDoc.bodyPartBindings.constBegin(); it != rec.extDoc.bodyPartBindings.constEnd(); ++it) {
                    const QJsonArray prevArr = prevSigMap.value(QString::number(it.key())).toArray();
                    const QVector<int>& pids = it.value();
                    if (prevArr.size() != pids.size()) {
                        canReusePrevSigs = false;
                        break;
                    }
                    for (int k = 0; k < pids.size(); ++k) {
                        const int pid = pids[k];
                        const QJsonObject prevSlot = prevArr[k].toObject();
                        const QString curName = model->getNameByPhyID(Physical_Part, pid).trimmed();
                        if (prevSlot.value(QStringLiteral("partId")).toInt(-1) != pid
                            || prevSlot.value(QStringLiteral("name")).toString().trimmed() != curName
                            || !prevSlot.contains(QStringLiteral("bboxCx"))) {
                            canReusePrevSigs = false;
                            break;
                        }
                    }
                    if (!canReusePrevSigs)
                        break;
                }
            }

            if (!canReusePrevSigs) {
                const auto extractLeaf = [](const QString& raw) -> QString {
                    QString s = raw.trimmed();
                    static const QRegularExpression sepRe(QStringLiteral("(?:->|::|[/\\\\|])"));
                    const QStringList segs = s.split(sepRe, QString::SkipEmptyParts);
                    return segs.isEmpty() ? s : segs.back().trimmed();
                };
                mMeshData* meshData = model->getMeshData();
                QMap<int, QJsonObject> partBaseSigCache;
                for (int pid : allBoundPartIds) {
                    const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                    QJsonObject sig;
                    sig.insert(QStringLiteral("partId"), pid);
                    sig.insert(QStringLiteral("name"), pname);
                    sig.insert(QStringLiteral("leafName"), extractLeaf(pname));
                    sig.insert(QStringLiteral("sigCached"), true);

                    bool gotBox = false;
                    const auto cacheIt = rec.partBBoxSigCache.constFind(pid);
                    if (cacheIt != rec.partBBoxSigCache.constEnd() && cacheIt->valid && cacheIt->name == pname) {
                        sig.insert(QStringLiteral("bboxCx"), double(cacheIt->center.x()));
                        sig.insert(QStringLiteral("bboxCy"), double(cacheIt->center.y()));
                        sig.insert(QStringLiteral("bboxCz"), double(cacheIt->center.z()));
                        sig.insert(QStringLiteral("bboxDx"), double(cacheIt->span.x()));
                        sig.insert(QStringLiteral("bboxDy"), double(cacheIt->span.y()));
                        sig.insert(QStringLiteral("bboxDz"), double(cacheIt->span.z()));
                        gotBox = true;
                    }
                    if (!gotBox) {
                        QVector3D dCenter, dSpan;
                        if (queryReliableCadPartBBox(model, geoEngine, pid, dCenter, dSpan, allBoundPartIds.size() <= 128)) {
                            sig.insert(QStringLiteral("bboxCx"), double(dCenter.x()));
                            sig.insert(QStringLiteral("bboxCy"), double(dCenter.y()));
                            sig.insert(QStringLiteral("bboxCz"), double(dCenter.z()));
                            sig.insert(QStringLiteral("bboxDx"), double(dSpan.x()));
                            sig.insert(QStringLiteral("bboxDy"), double(dSpan.y()));
                            sig.insert(QStringLiteral("bboxDz"), double(dSpan.z()));
                            rec.partBBoxSigCache.insert(pid, {pname, dCenter, dSpan, true});
                            gotBox = true;
                        }
                    }
                    if (!gotBox && meshData && !pname.isEmpty()) {
                        const auto bb = meshData->getBoundBoxSamePart(pname);
                        const QVector3D bSpan = bb.second - bb.first;
                        if (bSpan.lengthSquared() > 1e-10f
                            && std::isfinite(bSpan.x()) && std::isfinite(bSpan.y()) && std::isfinite(bSpan.z())) {
                            const QVector3D bCenter = 0.5f * (bb.first + bb.second);
                            const QVector3D absSpan(std::abs(bSpan.x()), std::abs(bSpan.y()), std::abs(bSpan.z()));
                            sig.insert(QStringLiteral("bboxCx"), double(bCenter.x()));
                            sig.insert(QStringLiteral("bboxCy"), double(bCenter.y()));
                            sig.insert(QStringLiteral("bboxCz"), double(bCenter.z()));
                            sig.insert(QStringLiteral("bboxDx"), double(absSpan.x()));
                            sig.insert(QStringLiteral("bboxDy"), double(absSpan.y()));
                            sig.insert(QStringLiteral("bboxDz"), double(absSpan.z()));
                            rec.partBBoxSigCache.insert(pid, {pname, bCenter, absSpan, true});
                        }
                    }
                    partBaseSigCache.insert(pid, sig);
                }

                QJsonObject bodySigsObj;
                for (auto it = rec.extDoc.bodyPartBindings.constBegin(); it != rec.extDoc.bodyPartBindings.constEnd(); ++it) {
                    const QString bodyKey = QString::number(it.key());
                    const QJsonArray prevArr = prevSigMap.value(bodyKey).toArray();
                    QJsonArray arr;
                    const QVector<int>& pids = it.value();
                    for (int slotIdx = 0; slotIdx < pids.size(); ++slotIdx) {
                        const int pid = pids[slotIdx];
                        if (!partBaseSigCache.contains(pid))
                            continue;
                        QJsonObject sig = partBaseSigCache.value(pid);
                        // 仅在同一 (bodyId, slotIdx) 槽位内继承历史体积/质心锚点，严禁跨运动体按旧 partId 混用
                        if (slotIdx < prevArr.size()) {
                            const QJsonObject prevSlot = prevArr[slotIdx].toObject();
                            if (prevSlot.contains(QStringLiteral("volumeMm3"))) {
                                bool sameGeom = (prevSlot.value(QStringLiteral("partId")).toInt(-1) == pid
                                                 && prevSlot.value(QStringLiteral("name")).toString().trimmed() == sig.value(QStringLiteral("name")).toString());
                                if (!sameGeom && prevSlot.contains(QStringLiteral("bboxCx")) && sig.contains(QStringLiteral("bboxCx"))) {
                                    const QVector3D pBc(float(prevSlot.value(QStringLiteral("bboxCx")).toDouble()),
                                                        float(prevSlot.value(QStringLiteral("bboxCy")).toDouble()),
                                                        float(prevSlot.value(QStringLiteral("bboxCz")).toDouble()));
                                    const QVector3D nBc(float(sig.value(QStringLiteral("bboxCx")).toDouble()),
                                                        float(sig.value(QStringLiteral("bboxCy")).toDouble()),
                                                        float(sig.value(QStringLiteral("bboxCz")).toDouble()));
                                    sameGeom = ((pBc - nBc).length() <= 1.0f);
                                }
                                if (sameGeom) {
                                    sig.insert(QStringLiteral("volumeMm3"), prevSlot.value(QStringLiteral("volumeMm3")));
                                    sig.insert(QStringLiteral("cx"), prevSlot.value(QStringLiteral("cx")));
                                    sig.insert(QStringLiteral("cy"), prevSlot.value(QStringLiteral("cy")));
                                    sig.insert(QStringLiteral("cz"), prevSlot.value(QStringLiteral("cz")));
                                }
                            }
                        }
                        arr.append(sig);
                    }
                    if (!arr.isEmpty())
                        bodySigsObj.insert(bodyKey, arr);
                }
                if (!bodySigsObj.isEmpty())
                    data.insert(QStringLiteral("assemblyBindingSignatures"), bodySigsObj);
            }
        }

        rec.extDoc.root.insert("motionData", data);
        captureCadAssemblyTransforms(model, rec);
        rec.jsonBaseline = current;
    }

    bool loadDocumentIntoRecord(const MotionOcc::NativeMotionDocument& doc,
                                ModelData::mModelData* model,
                                MotionModelRecord& rec,
                                QString* outWarning)
    {
        if (!model)
            return false;

        // 先按值拷贝输入文档，防止调用方直接传入 rec.extDoc 引用时被下方 rec.clearAll() 先行清空
        MotionOcc::NativeMotionDocument safeDoc = doc;
        // 独立运动数据可能只有参数化外形。有现成 CAD 的工程保持原绑定，不再构造第二套零件。
        if (!safeDoc.root.value("modelMigration").toObject().value("shapes").toArray().isEmpty() &&
            model->getMeshData() && model->getMeshData()->getAllPartIds().empty() &&
            !rec.extDoc.root.contains("modelMigration")) {
            QString reason;
            if (!Migration::buildImportedSolids(model,safeDoc,reason)) {
                if (outWarning) *outWarning=reason;
                return false;
            }
        }
        rec.clearAll();
        rec.extDoc = safeDoc;

        QJsonObject data = safeDoc.root.value("motionData").toObject();
        auto& matMgr = model->getManager<MaterialData::mMaterialManager>(Physical_Material);
        for (const auto& value : data.value("materials").toArray()) {
            const auto obj = value.toObject();
            const int id = obj.value("id").toInt(-1);
            if (id < 0) continue;
            if (!matMgr.getMaterialData(id))
                matMgr.AddMaterialData(readBaseMaterial(obj, id));
        }

        // 智能解析外部 JSON 中的部件绑定（兼容 geoEntityNames、geometryExchange、.mxmotion 内嵌部件表、
        // 空 STEP 装配父节点过滤、多模型全局 PartID 偏移以及单部件几何质心校验）
        mMeshData* meshData = model->getMeshData();
        if (meshData) {
            const auto allPartIds = meshData->getAllPartIds();
            GeoServer::mGeoEngineHandle* geoEngine =
                model->getGeoEngineDataMgr() ? &model->getGeoEngineDataMgr()->engine() : nullptr;

            // 1. 优先以几何引擎实体/拓扑面筛选有效叶部件（自动剔除空装配根与 .mxcae 重载遗留的无体积网格空壳）；
            //    仅当全模型均为纯有限元网格部件（无任何 CAD 拓扑面/实体）时才退回按网格包围盒筛选。
            QVector<int> leafPartIds;
            leafPartIds.reserve(static_cast<int>(allPartIds.size()));
            if (geoEngine) {
                for (int pid : allPartIds) {
                    const auto faces = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2);
                    const auto solids = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3);
                    if (!faces.empty() || !solids.empty())
                        leafPartIds.append(pid);
                }
            }
            if (leafPartIds.isEmpty()) {
                for (int pid : allPartIds) {
                    const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                    if (!pname.isEmpty()) {
                        const auto bb = meshData->getBoundBoxSamePart(pname);
                        if ((bb.second - bb.first).lengthSquared() > 1e-10f)
                            leafPartIds.append(pid);
                    }
                }
            }
            if (leafPartIds.isEmpty()) {
                for (int pid : allPartIds)
                    leafPartIds.append(pid);
            }

            QSet<int> leafPartSet;
            for (int pid : leafPartIds)
                leafPartSet.insert(pid);

            const auto normalizePartName = [](const QString& raw) -> QString {
                QString s = raw.trimmed();
                static const QRegularExpression parenSuffix(QStringLiteral("\\s*\\((\\d+)\\)$"));
                s.replace(parenSuffix, QStringLiteral("_\\1"));
                return s.toLower();
            };

            const auto extractLeafPartName = [](const QString& raw) -> QString {
                const QString s = raw.trimmed();
                static const QRegularExpression sepRe(QStringLiteral("(?:->|::|[/\\\\|])"));
                const QStringList segs = s.split(sepRe, QString::SkipEmptyParts);
                return segs.isEmpty() ? s : segs.back().trimmed();
            };

            QMap<QString, QList<int>> leafByExactName;
            QMap<QString, QList<int>> leafByNormName;
            QMap<QString, QList<int>> leafByShortLeafName;
            for (int pid : leafPartIds) {
                const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                if (!pname.isEmpty()) {
                    leafByExactName[pname].append(pid);
                    leafByNormName[normalizePartName(pname)].append(pid);
                    const QString shortLeaf = normalizePartName(extractLeafPartName(pname));
                    if (!shortLeaf.isEmpty())
                        leafByShortLeafName[shortLeaf].append(pid);
                }
            }

            // 2. 汇总交换部件名表（occurrence 优先于显示名，防止旧交换表中文重命名错位）及 .mxmotion 部件表
            QMap<int, QStringList> exchangePartNames;
            const QJsonObject gx = safeDoc.root.value(QStringLiteral("geometryExchange")).toObject();
            const bool hasGeometryExchange = !gx.isEmpty();
            for (const auto& pv : gx.value(QStringLiteral("parts")).toArray()) {
                const auto pObj = pv.toObject();
                const int pid = pObj.value(QStringLiteral("partId")).toInt(-1);
                QStringList cands;
                const QString pocc = pObj.value(QStringLiteral("occurrence")).toString().trimmed();
                const QString pname = pObj.value(QStringLiteral("name")).toString().trimmed();
                if (!pocc.isEmpty())
                    cands.append(pocc);
                if (!pname.isEmpty() && !cands.contains(pname))
                    cands.append(pname);
                if (pid > 0 && !cands.isEmpty())
                    exchangePartNames.insert(pid, cands);
            }
            const QJsonArray mxPartMeta = safeDoc.root.value(QStringLiteral("_mxmotionPartMeta")).toArray();
            const bool hasMxPartMeta = !mxPartMeta.isEmpty();
            for (const auto& mv : mxPartMeta) {
                const auto mObj = mv.toObject();
                const int pid = mObj.value(QStringLiteral("id")).toInt(-1);
                if (pid <= 0)
                    continue;
                QStringList cands = exchangePartNames.value(pid);
                for (const QString& key : {QStringLiteral("name"), QStringLiteral("sourceName")}) {
                    const QString val = mObj.value(key).toString().trimmed();
                    if (!val.isEmpty() && !cands.contains(val))
                        cands.append(val);
                }
                if (!cands.isEmpty())
                    exchangePartNames.insert(pid, cands);
            }

            QSet<int> claimedLeafParts;
            const auto matchPartByNames = [&](const QStringList& cands) -> int {
                for (const QString& cand : cands) {
                    const QString trimmed = cand.trimmed();
                    if (trimmed.isEmpty())
                        continue;
                    const auto exactList = leafByExactName.value(trimmed);
                    for (int pid : exactList)
                        if (!claimedLeafParts.contains(pid))
                            return pid;
                    if (!exactList.isEmpty())
                        return exactList.front();

                    const auto normList = leafByNormName.value(normalizePartName(trimmed));
                    for (int pid : normList)
                        if (!claimedLeafParts.contains(pid))
                            return pid;
                    if (!normList.isEmpty())
                        return normList.front();

                    const QString shortLeaf = normalizePartName(extractLeafPartName(trimmed));
                    if (!shortLeaf.isEmpty()) {
                        const auto leafList = leafByShortLeafName.value(shortLeaf);
                        for (int pid : leafList)
                            if (!claimedLeafParts.contains(pid))
                                return pid;
                        if (!leafList.isEmpty())
                            return leafList.front();
                    }
                }
                return -1;
            };

            // 3. 按需惰性缓存中小型装配体（<=128 个实体部件）的几何质心，用于单部件运动体的质心精校与兜底匹配
            bool centroidsComputed = false;
            QMap<int, QVector3D> leafCentroids;
            const auto ensureLeafCentroids = [&]() {
                if (centroidsComputed)
                    return;
                centroidsComputed = true;
                if (leafPartIds.size() > 128)
                    return;
                for (int pid : leafPartIds) {
                    const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                    bool hasBb = false;
                    QVector3D bbC, bbS;
                    if (!pname.isEmpty()) {
                        const auto bb = meshData->getBoundBoxSamePart(pname);
                        bbS = bb.second - bb.first;
                        if (bbS.lengthSquared() > 1e-10f
                            && std::isfinite(bbS.x()) && std::isfinite(bbS.y()) && std::isfinite(bbS.z())) {
                            hasBb = true;
                            bbC = 0.5f * (bb.first + bb.second);
                        }
                    }
                    bool inserted = false;
                    if (geoEngine) {
                        const auto gm = geoEngine->calcCalculatePartMass({pid}, 7.85e-6);
                        if (gm.mass > 1e-12 && std::isfinite(gm.centroid.x())
                            && std::isfinite(gm.centroid.y()) && std::isfinite(gm.centroid.z())) {
                            const QVector3D gmC(float(gm.centroid.x()), float(gm.centroid.y()), float(gm.centroid.z()));
                            if (!hasBb || (gmC - bbC).length() <= 0.55f * bbS.length() + 1.0f) {
                                leafCentroids.insert(pid, gmC);
                                inserted = true;
                            }
                        }
                    }
                    if (!inserted && hasBb)
                        leafCentroids.insert(pid, bbC);
                }
            };

            QJsonArray bodies = data.value("bodies").toArray();
            QStringList unboundNames;
            for (int i = 0; i < bodies.size(); ++i) {
                auto bodyObj = bodies[i].toObject();
                const int bodyId = bodyObj.value("id").toInt(-1);
                const auto idsArr = bodyObj.value("geoEntityIds").toArray();
                const auto namesArr = bodyObj.value("geoEntityNames").toArray();
                QVector<int> resolvedParts;

                // 导出时已核对的 STEP 实例序号优先于显示名。装配根和同名叶件在另一工程中的编号可以不同。
                if(gx.value("instanceOrder")=="step" && gx.value("parts").toArray().size()==leafPartIds.size()) {
                    const auto references=safeDoc.bodyPartBindings.value(bodyId);
                    for(int id:references) {
                        if(safeDoc.stepInstanceBindings && (id<1 || id>leafPartIds.size()))continue;
                        const int matched=safeDoc.stepInstanceBindings?leafPartIds.at(id-1):id;
                        if(!leafPartSet.contains(matched) || resolvedParts.contains(matched))continue;
                        resolvedParts.append(matched);
                    }
                    if(resolvedParts.size()!=references.size())resolvedParts.clear();
                    for(int matched:resolvedParts)claimedLeafParts.insert(matched);
                }
                // 优先级 1：显式 geoEntityNames（精确部件名匹配，天然免疫旧 XCAF 节点号与多模型 PartID 偏移）
                if (resolvedParts.isEmpty() && !namesArr.isEmpty()) {
                    for (int k = 0; k < namesArr.size(); ++k) {
                        const QString expName = namesArr[k].toString().trimmed();
                        if (expName.isEmpty())
                            continue;
                        const int matched = matchPartByNames({expName});
                        if (matched >= 0 && !resolvedParts.contains(matched)) {
                            resolvedParts.append(matched);
                            claimedLeafParts.insert(matched);
                        }
                    }
                }

                // 优先级 2：geometryExchange.bindings / .mxmotion nativeMotion.bindings
                if (resolvedParts.isEmpty() && safeDoc.bodyPartBindings.contains(bodyId)) {
                    for (int bindId : safeDoc.bodyPartBindings.value(bodyId)) {
                        int matched = -1;
                        if (exchangePartNames.contains(bindId)) {
                            matched = matchPartByNames(exchangePartNames.value(bindId));
                            // 纯刚体 v1 工程的持久部件号可以不从 1 开始。仅在唯一 BREP、
                            // 唯一运动体和唯一绑定都指向同一元数据时，才采用导入后的唯一叶号。
                            if (matched < 0 && !hasGeometryExchange && mxPartMeta.size() == 1
                                && bodies.size() == 1 && leafPartIds.size() == 1
                                && namesArr.isEmpty() && idsArr.size() == 1 && idsArr.first().toInt(-1) == bindId
                                && safeDoc.bodyPartBindings.size() == 1 && safeDoc.bodyPartBindings.value(bodyId).size() == 1
                                && mxPartMeta.first().toObject().value("id").toInt(-1) == bindId
                                && !claimedLeafParts.contains(leafPartIds.front())) {
                                matched = leafPartIds.front();
                            }
                            // 若交换表记录的是 STEP NAUO 实例号而 OCC 导入以 PRODUCT 命名（部件总数严格一致），按 1-based 顺序槽位兜底绑定
                            if (matched < 0 && bindId >= 1 && bindId <= leafPartIds.size()
                                && exchangePartNames.size() == leafPartIds.size()
                                && !claimedLeafParts.contains(leafPartIds[bindId - 1])) {
                                matched = leafPartIds[bindId - 1];
                            }
                        } else if (!hasGeometryExchange && !hasMxPartMeta && leafPartSet.contains(bindId)) {
                            matched = bindId;
                        }
                        if (matched >= 0 && !resolvedParts.contains(matched)) {
                            resolvedParts.append(matched);
                            claimedLeafParts.insert(matched);
                        }
                    }
                }

                // 优先级 3：针对单部件非自定义质心运动体，用几何真实质心校验/兜底（消除部件重命名或交换表名称错位）
                const int expectedCount = safeDoc.bodyPartBindings.contains(bodyId)
                    ? safeDoc.bodyPartBindings.value(bodyId).size()
                    : std::max(idsArr.size(), namesArr.size());
                const bool customMass = bodyObj.value("isCustomMassProps").toBool(false);
                if (expectedCount == 1 && !customMass && bodyObj.value("centerOfMass").isObject()) {
                    ensureLeafCentroids();
                    if (!leafCentroids.isEmpty()) {
                        const QJsonObject comObj = bodyObj.value("centerOfMass").toObject();
                        const QVector3D targetCom(
                            float(comObj.value("x").toDouble()),
                            float(comObj.value("y").toDouble()),
                            float(comObj.value("z").toDouble()));
                        const bool currentMismatch = resolvedParts.isEmpty()
                            || (leafCentroids.contains(resolvedParts.front())
                                && (leafCentroids.value(resolvedParts.front()) - targetCom).length() > 1.0f);
                        if (currentMismatch) {
                            int bestPid = -1;
                            float bestDist = 0.5f; // 0.5 mm 容差内精确锁定实测几何质心
                            for (auto it = leafCentroids.constBegin(); it != leafCentroids.constEnd(); ++it) {
                                if (claimedLeafParts.contains(it.key())
                                    && (resolvedParts.isEmpty() || it.key() != resolvedParts.front()))
                                    continue;
                                const float d = (it.value() - targetCom).length();
                                if (d < bestDist) {
                                    bestDist = d;
                                    bestPid = it.key();
                                }
                            }
                            if (bestPid >= 0) {
                                if (!resolvedParts.isEmpty())
                                    claimedLeafParts.remove(resolvedParts.front());
                                resolvedParts = {bestPid};
                                claimedLeafParts.insert(bestPid);
                            }
                        }
                    }
                }

                // 优先级 4：无名称且无交换表时的原始 ID 兜底
                if (resolvedParts.isEmpty() && namesArr.isEmpty() && !hasGeometryExchange && !hasMxPartMeta) {
                    for (int k = 0; k < idsArr.size(); ++k) {
                        const int rawId = idsArr[k].toInt(-1);
                        int matched = -1;
                        if (leafPartSet.contains(rawId)) {
                            matched = rawId;
                        } else if (rawId >= 1 && rawId <= leafPartIds.size()) {
                            matched = leafPartIds[rawId - 1];
                        }
                        if (matched >= 0 && !resolvedParts.contains(matched)) {
                            resolvedParts.append(matched);
                            claimedLeafParts.insert(matched);
                        }
                    }
                }

                if (resolvedParts.isEmpty() && (!idsArr.isEmpty() || !namesArr.isEmpty() || safeDoc.bodyPartBindings.contains(bodyId)))
                    unboundNames.append(bodyObj.value("name").toString());

                QJsonArray outIds, outNames;
                for (int pid : resolvedParts) {
                    outIds.append(pid);
                    outNames.append(model->getNameByPhyID(Physical_Part, pid));
                }
                bodyObj.insert("geoEntityIds", outIds);
                bodyObj.insert("geoEntityNames", outNames);
                bodies[i] = bodyObj;
                if (!resolvedParts.isEmpty())
                    rec.extDoc.bodyPartBindings.insert(bodyId, resolvedParts);
            }
            data.insert("bodies", bodies);
            rec.extDoc.stepInstanceBindings=false;
            rec.extDoc.root.remove(QStringLiteral("_mxmotionPartMeta"));
            rec.extDoc.root.insert("motionData", data);
            if (outWarning && !unboundNames.isEmpty()) {
                *outWarning = QStringLiteral("以下运动体在当前模型中未找到匹配的几何部件，请在运动体面板重新指定部件：%1")
                                  .arg(unboundNames.join(QStringLiteral("、")));
            }
        }

        loadExtraManagers(data, rec);
        MechIOFile::mIMotionJsonFile codec({}, model);

        for (const auto& v : data.value("bodies").toArray())
            if (auto* p = codec.jsonToBody(v.toObject())) rec.bodies.addData(p);
        for (const auto& v : data.value("joints").toArray())
            if (auto* p = codec.jsonToJoint(v.toObject())) rec.joints.addData(p);
        for (const auto& v : data.value("couplings").toArray()) {
            const auto obj = v.toObject();
            if (obj.value("couplingType").toString() == QLatin1String("Cam"))
                continue;
            if (auto* p = codec.jsonToCoupling(obj)) rec.couplings.addData(p);
        }
        for (const auto& v : data.value("springs").toArray())
            if (auto* p = codec.jsonToSpring(v.toObject())) rec.springs.addData(p);
        for (const auto& v : data.value("drives").toArray())
            if (auto* p = codec.jsonToDrive(v.toObject())) rec.drives.addData(p);
        for (const auto& v : data.value("markers").toArray())
            if (auto* p = codec.jsonToMarker(v.toObject())) rec.markers.addData(p);
        for (const auto& v : data.value("contacts").toArray())
            if (auto* p = codec.jsonToContact(v.toObject())) rec.contacts.addData(p);
        for (const auto& v : data.value("sensors").toArray())
            if (auto* p = codec.jsonToSensor(v.toObject())) rec.sensors.addData(p);
        for (const auto& v : data.value("controllers").toArray())
            if (auto* p = codec.jsonToController(v.toObject())) rec.controllers.addData(p);
        for (const auto& v : data.value("controlInputs").toArray())
            if (auto* p = codec.jsonToControlInput(v.toObject())) rec.controlInputs.addData(p);

        for (const auto& v : data.value("autoFlexBodies").toArray()) {
            auto obj = v.toObject();
            const auto embedded = obj.value("material").toObject();
            if (!embedded.isEmpty()) {
                int matId = obj.value("materialId").toInt(-1);
                if (matId < 0) matId = matMgr.createID();
                if (auto existing = matMgr.getMaterialData(matId)) {
                    const auto prev = writeBaseMaterial(*existing);
                    for (const auto* key : {"youngModulus", "poissonRatio", "density"}) {
                        if (embedded.contains(key) && prev.value(key) != embedded.value(key)) {
                            matId = matMgr.createID();
                            break;
                        }
                    }
                }
                if (!matMgr.getMaterialData(matId))
                    matMgr.AddMaterialData(readBaseMaterial(embedded, matId));
                obj.insert("materialId", matId);
            }
            if (auto* p = codec.jsonToAutoFlex(obj)) rec.autoFlexes.addData(p);
        }

        for (const auto& v : data.value("scenarios").toArray())
            if (auto* p = codec.jsonToScenario(v.toObject())) rec.scenarios.addData(p);

        // 5类集中力/力矩在 JSON 中分属独立数组，但内存统一共享 rec.forceElements 与 Physical_MotionVectorForce 映射键；
        // 若不同数组间存在相同 ID（如 vectorForces[1] 与 scalarTorques[1] 同为 id=1），自动重分配无冲突正整数 ID 并回写文档。
        {
            QSet<int> usedForceIds;
            int maxForceId = 0;
            const char* forceCols[] = {"vectorForces", "scalarForces", "scalarTorques", "threePointForces", "threePointTorques"};
            for (const char* col : forceCols) {
                for (const auto& v : data.value(QLatin1String(col)).toArray())
                    maxForceId = std::max(maxForceId, v.toObject().value("id").toInt(0));
            }
            bool anyForceIdReassigned = false;
            for (const char* col : forceCols) {
                const QString colKey = QString::fromLatin1(col);
                QJsonArray arr = data.value(colKey).toArray();
                bool colChanged = false;
                for (int i = 0; i < arr.size(); ++i) {
                    QJsonObject fObj = arr[i].toObject();
                    int fid = fObj.value("id").toInt(-1);
                    if (fid < 0) continue;
                    if (usedForceIds.contains(fid)) {
                        fid = ++maxForceId;
                        fObj.insert("id", fid);
                        arr[i] = fObj;
                        colChanged = true;
                        anyForceIdReassigned = true;
                    }
                    usedForceIds.insert(fid);
                }
                if (colChanged)
                    data.insert(colKey, arr);
            }
            if (anyForceIdReassigned)
                rec.extDoc.root.insert("motionData", data);
        }

        for (const auto& v : data.value("vectorForces").toArray())
            if (auto* p = codec.jsonToVectorForce(v.toObject())) rec.forceElements.addData(p);
        for (const auto& v : data.value("scalarForces").toArray())
            if (auto* p = codec.jsonToScalarForce(v.toObject())) rec.forceElements.addData(p);
        for (const auto& v : data.value("scalarTorques").toArray())
            if (auto* p = codec.jsonToScalarTorque(v.toObject())) rec.forceElements.addData(p);
        for (const auto& v : data.value("threePointForces").toArray())
            if (auto* p = codec.jsonToThreePointForce(v.toObject())) rec.forceElements.addData(p);
        for (const auto& v : data.value("threePointTorques").toArray())
            if (auto* p = codec.jsonToThreePointTorque(v.toObject())) rec.forceElements.addData(p);

        rec.jsonBaseline = exportTypedManagersToJson(model, rec);
        reconcileAssemblyPartBindings(model, rec);
        syncRecordToDocument(model, rec);
        return true;
    }

    void setRecordExtensionFields(ModelData::mModelData* model,
                                  MotionModelRecord& rec,
                                  const QString& collection,
                                  int id,
                                  const QJsonObject& fields)
    {
        syncRecordToDocument(model, rec);
        auto data = rec.extDoc.root.value("motionData").toObject();
        auto rows = data.value(collection).toArray();
        for (int i = 0; i < rows.size(); ++i) {
            auto row = rows[i].toObject();
            if (row.value("id").toInt(-1) != id)
                continue;
            for (auto it = fields.begin(); it != fields.end(); ++it) {
                if (it.value().isNull() || it.value().isUndefined())
                    row.remove(it.key());
                else
                    row.insert(it.key(), it.value());
            }
            rows[i] = row;
            data.insert(collection, rows);
            rec.extDoc.root.insert("motionData", data);
            MotionOcc::promoteMotionVersion(rec.extDoc.root,data);
            return;
        }
    }

    int nextExtendedEntityId(const MotionOcc::NativeMotionDocument& doc, const QString& collection)
    {
        int maxId = 0;
        for (const auto& v : doc.collection(collection))
            maxId = std::max(maxId, v.toObject().value("id").toInt(0));
        return maxId + 1;
    }

    void upsertExtendedEntity(ModelData::mModelData* model,
                              MotionModelRecord& rec,
                              const QString& collection,
                              const QJsonObject& row)
    {
        syncRecordToDocument(model, rec);
        if (!rec.extDoc.root.contains("formatVersion"))
            rec.extDoc.root.insert("formatVersion", 1);
        auto data = rec.extDoc.root.value("motionData").toObject();
        auto rows = data.value(collection).toArray();
        const int id = row.value("id").toInt(-1);
        bool replaced = false;
        for (int i = 0; i < rows.size(); ++i) {
            const QJsonObject existing = rows[i].toObject();
            if (existing.value("id").toInt(-1) == id) {
                QJsonObject merged = row;
                if (!merged.contains(QStringLiteral("schemX")) && existing.contains(QStringLiteral("schemX")))
                    merged.insert(QStringLiteral("schemX"), existing.value(QStringLiteral("schemX")));
                if (!merged.contains(QStringLiteral("schemY")) && existing.contains(QStringLiteral("schemY")))
                    merged.insert(QStringLiteral("schemY"), existing.value(QStringLiteral("schemY")));
                rows[i] = merged;
                replaced = true;
                break;
            }
        }
        if (!replaced)
            rows.append(row);
        data.insert(collection, rows);
        rec.extDoc.root.insert("motionData", data);
        MotionOcc::promoteMotionVersion(rec.extDoc.root,data);
    }

    void removeExtendedEntity(ModelData::mModelData* model,
                              MotionModelRecord& rec,
                              const QString& collection,
                              int id)
    {
        syncRecordToDocument(model, rec);
        auto data = rec.extDoc.root.value("motionData").toObject();
        const auto rows = data.value(collection).toArray();
        QJsonArray kept;
        for (const auto& v : rows) {
            if (v.toObject().value("id").toInt(-1) != id)
                kept.append(v);
        }
        data.insert(collection, kept);
        rec.extDoc.root.insert("motionData", data);
    }

    void setDocumentObjectField(ModelData::mModelData* model,
                                MotionModelRecord& rec,
                                const QString& topKey,
                                const QJsonObject& value)
    {
        syncRecordToDocument(model, rec);
        if (!rec.extDoc.root.contains("formatVersion"))
            rec.extDoc.root.insert("formatVersion", 1);
        auto data = rec.extDoc.root.value("motionData").toObject();
        if (value.isEmpty())
            data.remove(topKey);
        else
            data.insert(topKey, value);
        rec.extDoc.root.insert("motionData", data);
    }

    namespace
    {
        struct CadTransformCacheEntry
        {
            quint64 digest = 0;
            int totalParts = 0;
            int nonIdentityCount = 0;
        };

        QHash<int, CadTransformCacheEntry>& cadTransformCache()
        {
            static QHash<int, CadTransformCacheEntry> s_cache;
            return s_cache;
        }

        inline void hashFnv64Bytes(quint64& h, const void* data, size_t len)
        {
            const auto* p = static_cast<const unsigned char*>(data);
            for (size_t i = 0; i < len; ++i)
            {
                h ^= quint64(p[i]);
                h *= 1099511628211ULL;
            }
        }
    }

    bool captureCadAssemblyTransforms(ModelData::mModelData* model, MotionModelRecord& rec)
    {
        if (!model || !model->getGeoManager())
            return false;
        GeoNeutralData::mGeoPartManager* partMgr = model->getGeoManager()->getGeoPartMgr();
        GeoNeutralData::mGeoNeutralDataManager* dataMgr = partMgr ? partMgr->dataManager() : nullptr;
        if (!partMgr || !dataMgr)
            return false;

        const QList<int> allGnParts = partMgr->getPartList();
        const int modelId = model->getModelDataID();

        struct NonIdentityPartInfo
        {
            int occIdx = 0;
            int pid = 0;
            const GeoNeutralData::GN_Part* gnPart = nullptr;
            Mat4d worldMat{};
            QString pname;
        };
        QVector<NonIdentityPartInfo> nonIdentityParts;
        nonIdentityParts.reserve(allGnParts.size());

        // 快速计算 O(N_parts) 装配变换摘要（仅做矩阵与名称哈希，不遍历任何离散顶点）：
        // 若部件集合与世界变换矩阵未变化且文档中已有 cadPartWorldTransforms，直接 O(1) 复用，
        // 避免切树/打开求解方案面板时反复扫描整台大装配体数十万离散顶点。
        quint64 digest = 14695981039346656037ULL;
        const int totalParts = allGnParts.size();
        hashFnv64Bytes(digest, &totalParts, sizeof(totalParts));

        int occIdx = 0;
        GeoServer::mGeoEngineHandle* geoEngine =
            model->getGeoEngineDataMgr() ? &model->getGeoEngineDataMgr()->engine() : nullptr;
        for (int pid : allGnParts) {
            const GeoNeutralData::GN_Part* gnPart = dataMgr->findPart(pid);
            if (!gnPart)
                continue;
            // 仅对含几何实体的叶子部件按序编号（与宿主 .mxcae 几何段导出/导入顺序严格一致）
            if (gnPart->getGeoDiscreteData().globalPoints.empty()) {
                if (geoEngine) {
                    if (geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2).empty()
                        && geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3).empty()) {
                        continue;
                    }
                } else {
                    continue;
                }
            }
            const int curOcc = occIdx++;
            const Mat4d worldMat = computeGnPartWorldTransform(*dataMgr, pid);
            if (isIdentityMat4d(worldMat, 1e-7))
                continue;

            QString pname = gnPart->metadata().name().trimmed();
            if (pname.isEmpty())
                pname = model->getNameByPhyID(Physical_Part, pid).trimmed();

            hashFnv64Bytes(digest, &curOcc, sizeof(curOcc));
            hashFnv64Bytes(digest, &pid, sizeof(pid));
            const QByteArray nameUtf8 = pname.toUtf8();
            hashFnv64Bytes(digest, nameUtf8.constData(), size_t(nameUtf8.size()));
            for (double v : worldMat) {
                const qint64 qv = qint64(std::llround(v * 1e7));
                hashFnv64Bytes(digest, &qv, sizeof(qv));
            }
            nonIdentityParts.push_back({curOcc, pid, gnPart, worldMat, pname});
        }

        QJsonObject motionData = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
        const QJsonArray existingArr = motionData.value(QStringLiteral("cadPartWorldTransforms")).toArray();
        const auto cacheIt = cadTransformCache().constFind(modelId);
        if (cacheIt != cadTransformCache().constEnd()
            && cacheIt->digest == digest
            && cacheIt->totalParts == totalParts
            && cacheIt->nonIdentityCount == nonIdentityParts.size()
            && existingArr.size() == nonIdentityParts.size())
        {
            return !existingArr.isEmpty();
        }

        const auto extractLeaf = [](const QString& raw) -> QString {
            const QString s = raw.trimmed();
            static const QRegularExpression sepRe(QStringLiteral("(?:->|::|[/\\\\|])"));
            const QStringList segs = s.split(sepRe, QString::SkipEmptyParts);
            return segs.isEmpty() ? s : segs.back().trimmed();
        };

        QJsonArray xfArr;
        for (const auto& info : nonIdentityParts) {
            QJsonArray matJson;
            for (double v : info.worldMat)
                matJson.append(v);

            QJsonObject entry;
            entry.insert(QStringLiteral("occIndex"), info.occIdx);
            entry.insert(QStringLiteral("partId"), info.pid);
            entry.insert(QStringLiteral("name"), info.pname);
            entry.insert(QStringLiteral("leafName"), extractLeaf(info.pname));
            entry.insert(QStringLiteral("matrix"), matJson);

            QVector3D bCenter, bSpan;
            bool gotBox = false;
            const auto bbCacheIt = rec.partBBoxSigCache.constFind(info.pid);
            if (bbCacheIt != rec.partBBoxSigCache.constEnd() && bbCacheIt->valid && bbCacheIt->name == info.pname) {
                bCenter = bbCacheIt->center;
                bSpan = bbCacheIt->span;
                gotBox = true;
            } else if (computeDiscretePartBBox(*info.gnPart, bCenter, bSpan)) {
                rec.partBBoxSigCache.insert(info.pid, {info.pname, bCenter, bSpan, true});
                gotBox = true;
            }
            if (gotBox) {
                entry.insert(QStringLiteral("worldBboxCx"), double(bCenter.x()));
                entry.insert(QStringLiteral("worldBboxCy"), double(bCenter.y()));
                entry.insert(QStringLiteral("worldBboxCz"), double(bCenter.z()));
                entry.insert(QStringLiteral("worldBboxDx"), double(bSpan.x()));
                entry.insert(QStringLiteral("worldBboxDy"), double(bSpan.y()));
                entry.insert(QStringLiteral("worldBboxDz"), double(bSpan.z()));
            }
            xfArr.append(entry);
        }

        cadTransformCache().insert(modelId, {digest, totalParts, nonIdentityParts.size()});
        if (!xfArr.isEmpty()) {
            if (!rec.extDoc.root.contains(QStringLiteral("formatVersion")))
                rec.extDoc.root.insert(QStringLiteral("formatVersion"), 1);
            motionData.insert(QStringLiteral("cadPartWorldTransforms"), xfArr);
            rec.extDoc.root.insert(QStringLiteral("motionData"), motionData);
            return true;
        }
        return !existingArr.isEmpty();
    }

    bool restoreCadAssemblyTransforms(ModelData::mModelData* model,
                                      MotionModelRecord& rec,
                                      bool* outPartTableChanged)
    {
        if (outPartTableChanged)
            *outPartTableChanged = false;
        if (!model || !model->getGeoManager())
            return false;
        cadTransformCache().remove(model->getModelDataID());

        auto* geoMgr = model->getGeoManager();
        GeoNeutralData::mGeoPartManager* partMgr = geoMgr->getGeoPartMgr();
        GeoNeutralData::mGeoNeutralDataManager* dataMgr = partMgr ? partMgr->dataManager() : nullptr;
        if (!partMgr || !dataMgr)
            return false;

        GeoServer::mGeoEngineHandle* geoEngine =
            model->getGeoEngineDataMgr() ? &model->getGeoEngineDataMgr()->engine() : nullptr;
        mMeshData* meshData = model->getMeshData();

        const QList<int> allGnParts = partMgr->getPartList();
        if (allGnParts.isEmpty())
            return false;

        // 收集当前几何叶子部件（同时在重排前还原被导入器追加 _1/_2 后缀的部件名）
        static const QRegularExpression kAutoSuffixRe(QStringLiteral("^(.+)_(\\d+)$"));
        if (meshData) {
            QSet<QString> staleOldNames;
            for (auto it = meshData->_partdata.constBegin(); it != meshData->_partdata.constEnd(); ++it) {
                if (mPartData* pd = it.value()) {
                    if (!partMgr->containsPart(it.key())) {
                        const QString nm = pd->getPartName().trimmed();
                        if (!nm.isEmpty())
                            staleOldNames.insert(nm);
                    }
                }
            }
            if (!staleOldNames.isEmpty()) {
                QSet<QString> existingGnExactNames;
                for (int pid : allGnParts) {
                    if (const GeoNeutralData::GN_Part* gnPart = dataMgr->findPart(pid)) {
                        if (gnPart->getShape() > 0) {
                            const QString nm = gnPart->metadata().name().trimmed();
                            if (!nm.isEmpty())
                                existingGnExactNames.insert(nm);
                        }
                    }
                }
                for (int pid : allGnParts) {
                    const GeoNeutralData::GN_Part* gnPart = dataMgr->findPart(pid);
                    if (!gnPart || gnPart->getShape() <= 0)
                        continue;
                    const QString gnName = gnPart->metadata().name().trimmed();
                    const QRegularExpressionMatch sm = kAutoSuffixRe.match(gnName);
                    if (sm.hasMatch()) {
                        const QString baseCandidate = sm.captured(1).trimmed();
                        if (staleOldNames.contains(baseCandidate)
                            && !existingGnExactNames.contains(baseCandidate)
                            && partMgr->renamePartById(pid, baseCandidate)) {
                            existingGnExactNames.insert(baseCandidate);
                        }
                    }
                }
            }
        }

        // 1) 收集当前几何叶子部件（保持与 .mxcae 几何段一致的导入次序）
        struct LiveLeafPart {
            int pid = 0;
            int occIndex = 0;
            QString name;
            QString normName;
            QString leafNorm;
            QString baseLeafNorm;
        };
        const auto extractLeaf = [](const QString& raw) -> QString {
            const QString s = raw.trimmed();
            static const QRegularExpression sepRe(QStringLiteral("(?:->|::|[/\\\\|])"));
            const QStringList segs = s.split(sepRe, QString::SkipEmptyParts);
            return segs.isEmpty() ? s : segs.back().trimmed();
        };
        const auto stripDupSuffix = [](const QString& raw) -> QString {
            QString s = raw.trimmed().toLower();
            static const QRegularExpression dupRe(QStringLiteral("(?:\\s*\\(\\d+\\)|_\\d+|\\.\\d+)$"));
            s.replace(dupRe, QString());
            return s.trimmed();
        };

        QVector<LiveLeafPart> liveLeaves;
        for (int pid : allGnParts) {
            const GeoNeutralData::GN_Part* gnPart = dataMgr->findPart(pid);
            if (!gnPart)
                continue;
            if (gnPart->getGeoDiscreteData().globalPoints.empty()) {
                if (!geoEngine
                    || (geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2).empty()
                        && geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3).empty())) {
                    continue;
                }
            }
            LiveLeafPart lp;
            lp.pid = pid;
            lp.occIndex = liveLeaves.size();
            lp.name = gnPart->metadata().name().trimmed();
            if (lp.name.isEmpty())
                lp.name = model->getNameByPhyID(Physical_Part, pid).trimmed();
            lp.normName = lp.name.toLower();
            lp.leafNorm = extractLeaf(lp.name).toLower();
            lp.baseLeafNorm = stripDupSuffix(lp.leafNorm);
            liveLeaves.append(lp);
        }

        bool anyTransformed = false;
        if (!liveLeaves.isEmpty()) {
            QJsonObject motionData = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
            QJsonArray xfArr = motionData.value(QStringLiteral("cadPartWorldTransforms")).toArray();

            // 2) 兼容历史已保存的 .mxcae（尚未写入 cadPartWorldTransforms）：从引用的源 STEP 装配关系极速提取世界变换矩阵
            if (xfArr.isEmpty()) {
                QString stepPath = MotionModelStore::resolveSourceCadPath(rec).trimmed();
                if (stepPath.isEmpty()) {
                    const QJsonObject gx = rec.extDoc.root.value(QStringLiteral("geometryExchange")).toObject();
                    const QString hint = gx.value(QStringLiteral("sourceCadHint")).toString().trimmed();
                    const QString relStep = gx.value(QStringLiteral("stepFile")).toString().trimmed();
                    const QString projDir = !rec.lastProjectOrJsonPath.trimmed().isEmpty()
                        ? QFileInfo(rec.lastProjectOrJsonPath).absolutePath()
                        : rec.extDoc.baseDirectory;
                    if (!relStep.isEmpty() && !projDir.isEmpty()) {
                        const QString cand = QDir(projDir).filePath(relStep);
                        if (QFileInfo::exists(cand))
                            stepPath = QFileInfo(cand).absoluteFilePath();
                    }
                    if (stepPath.isEmpty() && !hint.isEmpty() && QFileInfo::exists(hint))
                        stepPath = QFileInfo(hint).absoluteFilePath();
                }
                if (!stepPath.isEmpty()
                    && (stepPath.endsWith(QStringLiteral(".step"), Qt::CaseInsensitive)
                        || stepPath.endsWith(QStringLiteral(".stp"), Qt::CaseInsensitive))
                    && QFileInfo::exists(stepPath)) {
                    QVector<StepLeafOccurrenceTransform> stepLeaves;
                    if (extractStepAssemblyWorldTransforms(stepPath, stepLeaves)) {
                        for (const auto& sl : stepLeaves) {
                            if (isIdentityMat4d(sl.worldMatrix, 1e-7))
                                continue;
                            QJsonArray matJson;
                            for (double v : sl.worldMatrix)
                                matJson.append(v);
                            QJsonObject entry;
                            entry.insert(QStringLiteral("occIndex"), sl.occIndex);
                            entry.insert(QStringLiteral("name"), sl.occName);
                            entry.insert(QStringLiteral("leafName"), extractLeaf(sl.occName.isEmpty() ? sl.productName : sl.occName));
                            entry.insert(QStringLiteral("productName"), sl.productName);
                            entry.insert(QStringLiteral("matrix"), matJson);
                            xfArr.append(entry);
                        }
                        if (!xfArr.isEmpty()) {
                            motionData.insert(QStringLiteral("cadPartWorldTransforms"), xfArr);
                            rec.extDoc.root.insert(QStringLiteral("motionData"), motionData);
                        }
                    }
                }
            }

            if (!xfArr.isEmpty()) {
                // 收集已记录的部件世界包围盒锚点（防未来宿主直接在定义形状烘焙 Location 时重复叠加变换）
                const QJsonObject sigMap = motionData.value(QStringLiteral("assemblyBindingSignatures")).toObject();
                QHash<QString, QVector3D> sigWorldCenterByLeaf;
                for (auto sit = sigMap.constBegin(); sit != sigMap.constEnd(); ++sit) {
                    for (const auto& sv : sit.value().toArray()) {
                        const QJsonObject so = sv.toObject();
                        if (so.contains(QStringLiteral("bboxCx"))) {
                            const QString ln = extractLeaf(so.value(QStringLiteral("name")).toString()).toLower();
                            if (!ln.isEmpty() && !sigWorldCenterByLeaf.contains(ln)) {
                                sigWorldCenterByLeaf.insert(ln, QVector3D(
                                    float(so.value(QStringLiteral("bboxCx")).toDouble()),
                                    float(so.value(QStringLiteral("bboxCy")).toDouble()),
                                    float(so.value(QStringLiteral("bboxCz")).toDouble())));
                            }
                        }
                    }
                }

                // 3) 逐条匹配并恢复 GN_Part::localTransform + 重新烘焙离散网格
                QSet<int> claimedLiveIdx;
                for (const auto& xv : xfArr) {
                    const QJsonObject xo = xv.toObject();
                    const QJsonArray matArr = xo.value(QStringLiteral("matrix")).toArray();
                    if (matArr.size() != 16)
                        continue;
                    Mat4d targetWorld = identityMat4d();
                    for (int k = 0; k < 16; ++k)
                        targetWorld[static_cast<size_t>(k)] = matArr[k].toDouble(targetWorld[static_cast<size_t>(k)]);
                    if (isIdentityMat4d(targetWorld, 1e-7))
                        continue;

                    const int expOcc = xo.value(QStringLiteral("occIndex")).toInt(-1);
                    const QString expName = xo.value(QStringLiteral("name")).toString().trimmed();
                    const QString expNorm = expName.toLower();
                    const QString expLeaf = extractLeaf(!xo.value(QStringLiteral("leafName")).toString().trimmed().isEmpty()
                                                            ? xo.value(QStringLiteral("leafName")).toString()
                                                            : expName).toLower();
                    const QString expProdLeaf = extractLeaf(xo.value(QStringLiteral("productName")).toString()).toLower();
                    const QString expBase = stripDupSuffix(expLeaf);
                    const QString expProdBase = stripDupSuffix(expProdLeaf);

                    int matchedIdx = -1;
                    if (expOcc >= 0 && expOcc < liveLeaves.size() && !claimedLiveIdx.contains(expOcc)) {
                        const auto& cand = liveLeaves[expOcc];
                        if (expLeaf.isEmpty()
                            || cand.leafNorm == expLeaf
                            || cand.baseLeafNorm == expBase
                            || (!expProdBase.isEmpty() && cand.baseLeafNorm == expProdBase)) {
                            matchedIdx = expOcc;
                        }
                    }
                    if (matchedIdx < 0 && !expNorm.isEmpty()) {
                        for (int pass = 0; pass < 3 && matchedIdx < 0; ++pass) {
                            for (int i = 0; i < liveLeaves.size(); ++i) {
                                if (claimedLiveIdx.contains(i))
                                    continue;
                                const auto& cand = liveLeaves[i];
                                const bool ok = (pass == 0) ? (cand.normName == expNorm)
                                              : (pass == 1) ? (!expLeaf.isEmpty() && cand.leafNorm == expLeaf)
                                                            : ((!expBase.isEmpty() && cand.baseLeafNorm == expBase)
                                                               || (!expProdBase.isEmpty() && cand.baseLeafNorm == expProdBase));
                                if (ok) {
                                    matchedIdx = i;
                                    break;
                                }
                            }
                        }
                    }
                    if (matchedIdx < 0)
                        continue;
                    claimedLiveIdx.insert(matchedIdx);

                    const int pid = liveLeaves[matchedIdx].pid;
                    GeoNeutralData::GN_Part* gnPart = dataMgr->findPart(pid);
                    if (!gnPart)
                        continue;

                    const Mat4d curWorld = computeGnPartWorldTransform(*dataMgr, pid);
                    if (maxAbsDiffMat4d(curWorld, targetWorld) <= 1e-6)
                        continue;

                    // 防重复叠加保护：若当前离散网格已经在世界位姿则跳过
                    QVector3D curCenter, curSpan;
                    const bool hasCurBbox = computeDiscretePartBBox(*gnPart, curCenter, curSpan);
                    if (hasCurBbox) {
                        if (xo.contains(QStringLiteral("worldBboxCx"))) {
                            const QVector3D expCenter(float(xo.value(QStringLiteral("worldBboxCx")).toDouble()),
                                                      float(xo.value(QStringLiteral("worldBboxCy")).toDouble()),
                                                      float(xo.value(QStringLiteral("worldBboxCz")).toDouble()));
                            if ((curCenter - expCenter).length() <= 0.5f)
                                continue;
                        } else if (sigWorldCenterByLeaf.contains(liveLeaves[matchedIdx].leafNorm)) {
                            const QVector3D sigCenter = sigWorldCenterByLeaf.value(liveLeaves[matchedIdx].leafNorm);
                            QVector3D movedCenter, movedSpan;
                            computeDiscretePartBBox(*gnPart, movedCenter, movedSpan, &targetWorld);
                            if ((curCenter - sigCenter).length() <= 0.5f
                                && (movedCenter - sigCenter).length() > 2.0f) {
                                continue;
                            }
                        }
                    }

                    const Mat4d parentWorld = computeGnPartParentWorldTransform(*dataMgr, pid);
                    const Mat4d localMat = mulMat4d(invertRigidOrAffineMat4d(parentWorld), targetWorld);
                    gnPart->setLocalTransform(GeoNeutralData::GN_Transform(localMat));

                    if (geoEngine) {
                        EventDispatcher::mGeoTessellationRequest req;
                        req.partID = static_cast<uint64_t>(pid);
                        req.forceUpdate = true;
                        const auto tessRes = geoEngine->partTessellation(req);
                        if (tessRes.succeeded() && gnPart->getGeoDiscreteData().globalPoints.empty()
                            && !tessRes.mesh.globalPoints.empty()) {
                            gnPart->setGeoDiscreteData(tessRes.mesh);
                        }
                    }
                    geoMgr->syncMeshEntityFromGN(pid, true);
                    anyTransformed = true;
                }
            }
        }

        // 4) 对齐 mMeshData::_partdata 与 mGeoPartManager，并将旧 partID 下已划分的有限元网格无损迁移到重排后的新 partID：
        //    当原 STEP 含装配父容器（如叶部件原 ID 为 5..25）时，.mxcae 反序列化先读入 _meshData(5..25)，
        //    再由 loadEngineGeometrySection 导入扁平叶部件（1..21），导致旧 partID（如 22 的柔性体四面体网格）
        //    与新 GN_Part ID（如 18）错位。此处基于部件名 + 世界空间包围盒进行一对一匹配并重构新 ID 的 mPartData。
        if (meshData) {
            auto partHasMeshData = [](const mPartData* pd) -> bool {
                if (!pd)
                    return false;
                return pd->_parteledata.currentelenum > 0
                    || pd->_partfacedata.currentelenum > 0
                    || !pd->_partedgedata.nodesurfaceids.empty();
            };

            auto computePartMeshBBox = [meshData](const mPartData* pd, QVector3D& outCenter, QVector3D& outSpan) -> bool {
                if (!meshData || !pd)
                    return false;
                float minX = 1e30f, minY = 1e30f, minZ = 1e30f;
                float maxX = -1e30f, maxY = -1e30f, maxZ = -1e30f;
                int validPts = 0;
                if (pd->_parteledata._ele_node_count > 0 && pd->_parteledata.nodeids) {
                    const long long int nIds = pd->_parteledata._ele_node_count;
                    for (long long int i = 0; i < nIds; ++i) {
                        const QVector3D p = meshData->getVectorById(pd->_parteledata.nodeids[i]);
                        if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z()))
                            continue;
                        minX = std::min(minX, p.x()); maxX = std::max(maxX, p.x());
                        minY = std::min(minY, p.y()); maxY = std::max(maxY, p.y());
                        minZ = std::min(minZ, p.z()); maxZ = std::max(maxZ, p.z());
                        ++validPts;
                    }
                }
                if (validPts < 2)
                    return false;
                outCenter = QVector3D(0.5f * (minX + maxX), 0.5f * (minY + maxY), 0.5f * (minZ + maxZ));
                outSpan = QVector3D(maxX - minX, maxY - minY, maxZ - minZ);
                return true;
            };

            auto clonePartDataWithNewId = [](mPartData* src, const QString& newName, int newPid, int newPartType) -> mPartData* {
                if (!src)
                    return nullptr;
                QByteArray raw;
                {
                    QBuffer wbuf(&raw);
                    wbuf.open(QIODevice::WriteOnly);
                    QDataStream out(&wbuf);
                    out.setVersion(QDataStream::Qt_5_13);
                    out << *src;
                }
                auto* dst = new mPartData(newName, static_cast<uint64_t>(newPid), newPartType);
                {
                    QBuffer rbuf(&raw);
                    rbuf.open(QIODevice::ReadOnly);
                    QDataStream in(&rbuf);
                    in.setVersion(QDataStream::Qt_5_13);
                    InStreammPartDataV3(in, *dst);
                }
                dst->setPartName(newName);
                dst->setPartType(newPartType);
                return dst;
            };

            struct LiveGeoPartInfo {
                int pid = -1;
                QString name;
                QString normName;
                QString leafNorm;
                QString baseLeafNorm;
                bool hasBbox = false;
                QVector3D center;
                QVector3D span;
            };
            QVector<LiveGeoPartInfo> geoInfos;
            QHash<int, int> geoIdxByPid;
            for (int pid : allGnParts) {
                const GeoNeutralData::GN_Part* gnPart = dataMgr->findPart(pid);
                if (!gnPart || gnPart->getShape() <= 0)
                    continue;
                LiveGeoPartInfo gi;
                gi.pid = pid;
                gi.name = gnPart->metadata().name().trimmed();
                gi.normName = gi.name.toLower();
                gi.leafNorm = extractLeaf(gi.name).toLower();
                gi.baseLeafNorm = stripDupSuffix(gi.leafNorm);
                if (computeDiscretePartBBox(*gnPart, gi.center, gi.span)) {
                    gi.hasBbox = true;
                } else if (geoEngine) {
                    try {
                        const auto bb = geoEngine->geoCalculate().getBoundingBox(pid);
                        if (std::isfinite(bb.first.x()) && std::isfinite(bb.second.x())
                            && (bb.second - bb.first).lengthSquared() > 1e-10f) {
                            gi.center = 0.5f * (bb.first + bb.second);
                            gi.span = QVector3D(std::abs(bb.second.x() - bb.first.x()),
                                                std::abs(bb.second.y() - bb.first.y()),
                                                std::abs(bb.second.z() - bb.first.z()));
                            gi.hasBbox = true;
                        }
                    } catch (...) {
                    }
                }
                geoIdxByPid.insert(pid, geoInfos.size());
                geoInfos.append(gi);
            }

            struct OldPartInfo {
                int oldPid = -1;
                QString name;
                QString normName;
                QString leafNorm;
                QString baseLeafNorm;
                bool hasMesh = false;
                bool hasBbox = false;
                QVector3D meshCenter;
                QVector3D meshSpan;
            };
            struct SavedPartVisual {
                QColor partColor;
                QColor innerColor;
                ushort alpha = 255;
                bool geoMask = false;
            };

            QVector<OldPartInfo> oldInfos;
            QHash<int, OldPartInfo> oldInfoByPid;
            QHash<QString, SavedPartVisual> visualByName;
            for (auto it = meshData->_partdata.constBegin(); it != meshData->_partdata.constEnd(); ++it) {
                mPartData* pd = it.value();
                if (!pd)
                    continue;
                OldPartInfo oi;
                oi.oldPid = it.key();
                oi.name = pd->getPartName().trimmed();
                oi.normName = oi.name.toLower();
                oi.leafNorm = extractLeaf(oi.name).toLower();
                oi.baseLeafNorm = stripDupSuffix(oi.leafNorm);
                oi.hasMesh = partHasMeshData(pd);
                if (oi.hasMesh)
                    oi.hasBbox = computePartMeshBBox(pd, oi.meshCenter, oi.meshSpan);
                if (!oi.name.isEmpty() && !visualByName.contains(oi.name)) {
                    visualByName.insert(oi.name, {pd->getPartColor(), pd->getPartInnerColor(), pd->getPartAlpha(), pd->getGeoPartMask()});
                }
                oldInfoByPid.insert(oi.oldPid, oi);
                oldInfos.append(oi);
            }

            auto bboxMatches = [](const QVector3D& c1, const QVector3D& s1,
                                  const QVector3D& c2, const QVector3D& s2,
                                  float ratio, float minMm) -> bool {
                const float diag = std::max(s1.length(), s2.length());
                const float tol = std::max(minMm, ratio * diag);
                return (c1 - c2).length() <= tol
                    && (s1 - s2).length() <= std::max(tol, 0.18f * diag);
            };

            // 幂等快检：若全部部件 ID、内部 _partID、名称及网格空间包围盒已完全对齐，直接跳过
            bool needsAlign = false;
            for (const auto& oi : oldInfos) {
                if (!partMgr->containsPart(oi.oldPid)) {
                    if (!oi.hasMesh) {
                        needsAlign = true;
                        break;
                    }
                    // 检查不在 PartManager 的有网格部件是否能匹配到某个活几何部件
                    for (const auto& gi : geoInfos) {
                        const bool nameHit = (!oi.normName.isEmpty() && (oi.normName == gi.normName || oi.leafNorm == gi.leafNorm));
                        const bool boxHit = (oi.hasBbox && gi.hasBbox && bboxMatches(oi.meshCenter, oi.meshSpan, gi.center, gi.span, 0.15f, 3.0f));
                        if (nameHit || boxHit) {
                            needsAlign = true;
                            break;
                        }
                    }
                    if (needsAlign)
                        break;
                }
            }
            if (!needsAlign) {
                for (const auto& gi : geoInfos) {
                    mPartData* pd = meshData->getPartData(gi.pid);
                    if (!pd || pd->getPartID() != static_cast<uint64_t>(gi.pid)) {
                        needsAlign = true;
                        break;
                    }
                    if (!gi.name.isEmpty() && pd->getPartName().trimmed() != gi.name) {
                        needsAlign = true;
                        break;
                    }
                    if (oldInfoByPid.contains(gi.pid)) {
                        const auto& oi = oldInfoByPid[gi.pid];
                        if (oi.hasMesh && oi.hasBbox && gi.hasBbox
                            && !bboxMatches(oi.meshCenter, oi.meshSpan, gi.center, gi.span, 0.25f, 5.0f)) {
                            needsAlign = true;
                            break;
                        }
                    }
                }
            }

            if (needsAlign && !geoInfos.isEmpty()) {
                // 为每个有网格的旧 mPartData 寻找唯一对应的活几何部件 gnPid
                QHash<int, int> geoPidToMeshedOldPid;
                QSet<int> claimedMeshedOldPids;

                auto tryClaim = [&](int gPid, int oPid) {
                    geoPidToMeshedOldPid.insert(gPid, oPid);
                    claimedMeshedOldPids.insert(oPid);
                };

                // Pass 0：原 ID 相同且名称与包围盒均吻合，优先原地锁定
                for (const auto& oi : oldInfos) {
                    if (!oi.hasMesh || !geoIdxByPid.contains(oi.oldPid))
                        continue;
                    const auto& gi = geoInfos[geoIdxByPid[oi.oldPid]];
                    const bool nameOk = (oi.normName.isEmpty() || gi.normName.isEmpty()
                                         || oi.normName == gi.normName || oi.leafNorm == gi.leafNorm);
                    const bool boxOk = (!oi.hasBbox || !gi.hasBbox
                                        || bboxMatches(oi.meshCenter, oi.meshSpan, gi.center, gi.span, 0.18f, 3.0f));
                    if (nameOk && boxOk)
                        tryClaim(gi.pid, oi.oldPid);
                }

                // Pass 1：名称匹配（精确/规范/叶名/去后缀）+ 世界空间包围盒吻合
                for (const auto& oi : oldInfos) {
                    if (!oi.hasMesh || claimedMeshedOldPids.contains(oi.oldPid))
                        continue;
                    int bestGeoPid = -1;
                    float bestDist = 1e30f;
                    for (const auto& gi : geoInfos) {
                        if (geoPidToMeshedOldPid.contains(gi.pid))
                            continue;
                        const bool nameHit = (!oi.normName.isEmpty() && (oi.normName == gi.normName
                                              || oi.leafNorm == gi.leafNorm
                                              || (!oi.baseLeafNorm.isEmpty() && oi.baseLeafNorm == gi.baseLeafNorm)));
                        if (!nameHit)
                            continue;
                        if (oi.hasBbox && gi.hasBbox) {
                            if (!bboxMatches(oi.meshCenter, oi.meshSpan, gi.center, gi.span, 0.18f, 3.0f))
                                continue;
                            const float d = (oi.meshCenter - gi.center).length();
                            if (d < bestDist) {
                                bestDist = d;
                                bestGeoPid = gi.pid;
                            }
                        } else if (bestGeoPid < 0) {
                            bestGeoPid = gi.pid;
                        }
                    }
                    if (bestGeoPid >= 0)
                        tryClaim(bestGeoPid, oi.oldPid);
                }

                // Pass 2：纯三维世界空间包围盒最近匹配（兜底重命名或重名子件）
                for (const auto& oi : oldInfos) {
                    if (!oi.hasMesh || claimedMeshedOldPids.contains(oi.oldPid) || !oi.hasBbox)
                        continue;
                    int bestGeoPid = -1;
                    float bestDist = 1e30f;
                    for (const auto& gi : geoInfos) {
                        if (geoPidToMeshedOldPid.contains(gi.pid) || !gi.hasBbox)
                            continue;
                        if (!bboxMatches(oi.meshCenter, oi.meshSpan, gi.center, gi.span, 0.12f, 2.0f))
                            continue;
                        const float d = (oi.meshCenter - gi.center).length();
                        if (d < bestDist) {
                            bestDist = d;
                            bestGeoPid = gi.pid;
                        }
                    }
                    if (bestGeoPid >= 0)
                        tryClaim(bestGeoPid, oi.oldPid);
                }

                // Pass 3：无包围盒时的精确名称兜底
                for (const auto& oi : oldInfos) {
                    if (!oi.hasMesh || claimedMeshedOldPids.contains(oi.oldPid) || oi.normName.isEmpty())
                        continue;
                    for (const auto& gi : geoInfos) {
                        if (geoPidToMeshedOldPid.contains(gi.pid))
                            continue;
                        if (oi.normName == gi.normName || oi.leafNorm == gi.leafNorm) {
                            tryClaim(gi.pid, oi.oldPid);
                            break;
                        }
                    }
                }

                // 原子摘除旧 _partdata 并按新 GN_Part ID 无冲突重建（彻底避免交叉重叠覆盖）
                QHash<int, mPartData*> detached;
                const QList<int> oldKeys = meshData->_partdata.keys();
                for (int k : oldKeys) {
                    if (mPartData* pd = meshData->_partdata.take(k))
                        detached.insert(k, pd);
                }

                int maxAssignedPid = 0;
                for (const auto& gi : geoInfos) {
                    maxAssignedPid = std::max(maxAssignedPid, gi.pid);
                    const QString targetName = !gi.name.isEmpty() ? gi.name : QStringLiteral("Part_%1").arg(gi.pid);
                    if (geoPidToMeshedOldPid.contains(gi.pid)) {
                        const int srcOldPid = geoPidToMeshedOldPid.value(gi.pid);
                        mPartData* srcPd = detached.take(srcOldPid);
                        if (srcPd) {
                            if (srcOldPid == gi.pid && srcPd->getPartID() == static_cast<uint64_t>(gi.pid)) {
                                srcPd->setPartName(targetName);
                                srcPd->setPartType(3);
                                meshData->_partdata.insert(gi.pid, srcPd);
                            } else {
                                mPartData* migrated = clonePartDataWithNewId(srcPd, targetName, gi.pid, 3);
                                meshData->_partdata.insert(gi.pid, migrated);
                                delete srcPd;
                            }
                            continue;
                        }
                    }

                    mPartData* dstPd = nullptr;
                    if (detached.contains(gi.pid)) {
                        mPartData* cand = detached.value(gi.pid);
                        if (cand && !partHasMeshData(cand) && cand->getPartID() == static_cast<uint64_t>(gi.pid)) {
                            dstPd = detached.take(gi.pid);
                            dstPd->setPartName(targetName);
                            dstPd->setPartType(1);
                        }
                    }
                    if (!dstPd)
                        dstPd = new mPartData(targetName, static_cast<uint64_t>(gi.pid), 1);
                    if (visualByName.contains(targetName)) {
                        const auto& vis = visualByName[targetName];
                        dstPd->setPartColor(vis.partColor);
                        dstPd->setPartInnerColor(vis.innerColor);
                        dstPd->setPartAlpha(vis.alpha);
                        dstPd->setGeoPartMask(vis.geoMask);
                    }
                    meshData->_partdata.insert(gi.pid, dstPd);
                }

                // 处理剩余条目：保留无几何对应的纯外部有限元网格部件（遇 ID 碰撞自动顺延新号），清理无网格残留空壳
                for (auto it = detached.begin(); it != detached.end(); ++it) {
                    const int remPid = it.key();
                    mPartData* remPd = it.value();
                    if (!remPd)
                        continue;
                    if (partHasMeshData(remPd)) {
                        if (!meshData->_partdata.contains(remPid) && remPd->getPartID() == static_cast<uint64_t>(remPid)) {
                            meshData->_partdata.insert(remPid, remPd);
                            maxAssignedPid = std::max(maxAssignedPid, remPid);
                        } else {
                            const int freePid = ++maxAssignedPid;
                            const QString nm = remPd->getPartName().trimmed().isEmpty()
                                ? QStringLiteral("MeshPart_%1").arg(freePid)
                                : remPd->getPartName().trimmed();
                            mPartData* relocated = clonePartDataWithNewId(remPd, nm, freePid, 2);
                            meshData->_partdata.insert(freePid, relocated);
                            delete remPd;
                        }
                    } else if (partMgr->containsPart(remPid) && !meshData->_partdata.contains(remPid)) {
                        meshData->_partdata.insert(remPid, remPd);
                        maxAssignedPid = std::max(maxAssignedPid, remPid);
                    } else {
                        delete remPd;
                    }
                }

                if (outPartTableChanged)
                    *outPartTableChanged = true;
                mMotionFlexBridge::invalidateFlexPreviewCache(model->getModelDataID(), -1);
            }
        }

        return anyTransformed;
    }

    bool reconcileAssemblyPartBindings(ModelData::mModelData* model, MotionModelRecord& rec)
    {
        if (!model)
            return false;
        if (rec.jsonBaseline.isEmpty() && !rec.extDoc.root.value(QStringLiteral("motionData")).toObject().isEmpty())
            rec.jsonBaseline = exportTypedManagersToJson(model, rec);
        mMeshData* meshData = model->getMeshData();
        if (!meshData)
            return false;

        const auto allPartIds = meshData->getAllPartIds();
        if (allPartIds.empty())
            return false;

        GeoServer::mGeoEngineHandle* geoEngine =
            model->getGeoEngineDataMgr() ? &model->getGeoEngineDataMgr()->engine() : nullptr;

        QVector<int> leafPartIds;
        leafPartIds.reserve(static_cast<int>(allPartIds.size()));
        bool hasCadLeaves = false;
        if (geoEngine) {
            for (int pid : allPartIds) {
                const auto faces = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2);
                const auto solids = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3);
                if (!faces.empty() || !solids.empty())
                    leafPartIds.append(pid);
            }
            hasCadLeaves = !leafPartIds.isEmpty();
        }
        if (leafPartIds.isEmpty()) {
            for (int pid : allPartIds) {
                const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                if (!pname.isEmpty()) {
                    const auto bb = meshData->getBoundBoxSamePart(pname);
                    if ((bb.second - bb.first).lengthSquared() > 1e-10f)
                        leafPartIds.append(pid);
                }
            }
        }
        if (leafPartIds.isEmpty()) {
            for (int pid : allPartIds)
                leafPartIds.append(pid);
        }

        QSet<int> leafPartSet;
        for (int pid : leafPartIds)
            leafPartSet.insert(pid);

        // 已由实例顺序和实际归属共同确认的可调装配，铰点调整会改变包围盒。
        // 使用上一姿态的质心重配会把移动后的销轴从所属运动体中误删。
        const auto exchange=rec.extDoc.root["geometryExchange"].toObject();
        if(hasCadLeaves && exchange["instanceOrder"]=="step" &&
           exchange["parts"].toArray().size()==leafPartIds.size() &&
           (!exchange["jointPlacements"].toArray().isEmpty() || !rec.extDoc.root.value("assemblyOffsets").toArray().isEmpty() ||
            !rec.extDoc.root.value("assemblyPositions").toArray().isEmpty())){
            const auto bindings=exchange["bindings"].toArray();
            bool confirmed=!bindings.isEmpty() && bindings.size()==rec.extDoc.bodyPartBindings.size();
            QSet<int> identified;
            for(auto item:bindings){
                const auto row=item.toObject();const int body=row["bodyId"].toInt(-1);
                const auto live=rec.relationMap.getSet(Physical_MotionBody,body,Physical_Part,MapRelation_None);
                const auto instances=row["partIds"].toArray();
                if(body<0 || identified.contains(body) || int(live.size())!=instances.size()){confirmed=false;break;}
                identified.insert(body);
                QSet<int> visited;
                for(auto position:instances){
                    const int index=position.toInt()-1;
                    if(index<0 || index>=leafPartIds.size() || visited.contains(index) || !live.count(leafPartIds[index])){
                        confirmed=false;break;
                    }
                    visited.insert(index);
                }
                if(!confirmed)break;
            }
            if(confirmed)return false;
        }

        const auto normalizeName = [](const QString& raw) -> QString {
            QString s = raw.trimmed();
            static const QRegularExpression parenSuffix(QStringLiteral("\\s*\\((\\d+)\\)$"));
            s.replace(parenSuffix, QStringLiteral("_\\1"));
            return s.toLower();
        };
        const auto extractLeaf = [](const QString& raw) -> QString {
            const QString s = raw.trimmed();
            static const QRegularExpression sepRe(QStringLiteral("(?:->|::|[/\\\\|])"));
            const QStringList segs = s.split(sepRe, QString::SkipEmptyParts);
            return segs.isEmpty() ? s : segs.back().trimmed();
        };

        struct LivePartGeom
        {
            QString exactName;
            QString normName;
            QString leafNormName;
            bool hasGeom = false;
            double volumeMm3 = 0.0;
            QVector3D centroid;
            bool hasBbox = false;
            QVector3D bboxCenter;
            QVector3D bboxSpan;
        };

        QJsonObject data = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
        const QJsonObject sigMap = data.value(QStringLiteral("assemblyBindingSignatures")).toObject();
        bool anySigHasVolume = false;
        for (auto sit = sigMap.constBegin(); sit != sigMap.constEnd() && !anySigHasVolume; ++sit) {
            for (const auto& sv : sit.value().toArray()) {
                if (sv.toObject().contains(QStringLiteral("volumeMm3"))) {
                    anySigHasVolume = true;
                    break;
                }
            }
        }

        QMap<int, LivePartGeom> liveParts;
        bool geomComputed = false;
        const auto ensureLiveGeom = [&]() {
            if (geomComputed)
                return;
            geomComputed = true;
            for (int pid : leafPartIds) {
                LivePartGeom g;
                g.exactName = model->getNameByPhyID(Physical_Part, pid).trimmed();
                g.normName = normalizeName(g.exactName);
                g.leafNormName = normalizeName(extractLeaf(g.exactName));
                if (leafPartIds.size() <= 512) {
                    QVector3D dCenter, dSpan;
                    if (queryReliableCadPartBBox(model, geoEngine, pid, dCenter, dSpan, leafPartIds.size() <= 256)) {
                        g.hasBbox = true;
                        g.bboxCenter = dCenter;
                        g.bboxSpan = dSpan;
                    }
                }
                if (!hasCadLeaves && !g.hasBbox && !g.exactName.isEmpty() && leafPartIds.size() <= 512) {
                    const auto bb = meshData->getBoundBoxSamePart(g.exactName);
                    const QVector3D span = bb.second - bb.first;
                    if (span.lengthSquared() > 1e-10f
                        && std::isfinite(span.x()) && std::isfinite(span.y()) && std::isfinite(span.z())) {
                        g.hasBbox = true;
                        g.bboxCenter = 0.5f * (bb.first + bb.second);
                        g.bboxSpan = QVector3D(std::abs(span.x()), std::abs(span.y()), std::abs(span.z()));
                    }
                }
                if (geoEngine && leafPartIds.size() <= 64 && (anySigHasVolume || !g.hasBbox)) {
                    try {
                        const auto gm = geoEngine->calcCalculatePartMass({pid}, 1.0);
                        if (gm.mass > 1e-9 && std::isfinite(gm.mass)
                            && std::isfinite(gm.centroid.x())
                            && std::isfinite(gm.centroid.y())
                            && std::isfinite(gm.centroid.z())) {
                            const QVector3D gmC(float(gm.centroid.x()), float(gm.centroid.y()), float(gm.centroid.z()));
                            g.hasGeom = true;
                            g.volumeMm3 = gm.mass;
                            g.centroid = gmC;
                        }
                    } catch (...) {
                    }
                }
                liveParts.insert(pid, g);
            }
        };

        QJsonArray bodiesArr = data.value(QStringLiteral("bodies")).toArray();
        QMap<int, QJsonObject> bodyJsonById;
        for (const auto& bv : bodiesArr) {
            const auto bo = bv.toObject();
            bodyJsonById.insert(bo.value(QStringLiteral("id")).toInt(-1), bo);
        }

        // 快速检测是否存在失效 PartID 或与记录几何指纹不一致的错位绑定
        bool needsRebind = false;
        for (int bodyId : rec.bodies.getAllIDs()) {
            const auto curSet = rec.relationMap.getSet(Physical_MotionBody, bodyId, Physical_Part, MapRelation_None);
            const QJsonArray sigArr = sigMap.value(QString::number(bodyId)).toArray();
            if (curSet.empty() && (!sigArr.isEmpty() || !bodyJsonById.value(bodyId).value(QStringLiteral("geoEntityNames")).toArray().isEmpty())) {
                needsRebind = true;
                break;
            }
            for (int pid : curSet) {
                if (!leafPartSet.contains(pid)) {
                    needsRebind = true;
                    break;
                }
            }
            if (needsRebind)
                break;
            if (!sigArr.isEmpty()) {
                ensureLiveGeom();
                for (const auto& sv : sigArr) {
                    const auto so = sv.toObject();
                    const int origPid = so.value(QStringLiteral("partId")).toInt(-1);
                    if (curSet.count(origPid)) {
                        const auto& lp = liveParts.value(origPid);
                        if (so.contains(QStringLiteral("cx")) && lp.hasGeom) {
                            const QVector3D expC(float(so.value(QStringLiteral("cx")).toDouble()),
                                                 float(so.value(QStringLiteral("cy")).toDouble()),
                                                 float(so.value(QStringLiteral("cz")).toDouble()));
                            if ((lp.centroid - expC).length() > 1.0f) {
                                needsRebind = true;
                                break;
                            }
                        } else if (so.contains(QStringLiteral("bboxCx")) && lp.hasBbox) {
                            const QVector3D expBc(float(so.value(QStringLiteral("bboxCx")).toDouble()),
                                                  float(so.value(QStringLiteral("bboxCy")).toDouble()),
                                                  float(so.value(QStringLiteral("bboxCz")).toDouble()));
                            if ((lp.bboxCenter - expBc).length() > 1.0f) {
                                needsRebind = true;
                                break;
                            }
                        }
                    }
                }
            }
            if (needsRebind)
                break;
        }

        if (!needsRebind)
            return false;

        ensureLiveGeom();
        QSet<int> claimed;
        bool anyChanged = false;

        for (int bodyId : rec.bodies.getAllIDs()) {
            const QJsonObject bJson = bodyJsonById.value(bodyId);
            const QJsonArray sigArr = sigMap.value(QString::number(bodyId)).toArray();
            const QJsonArray namesArr = bJson.value(QStringLiteral("geoEntityNames")).toArray();
            const auto curSet = rec.relationMap.getSet(Physical_MotionBody, bodyId, Physical_Part, MapRelation_None);

            const int slotCount = !sigArr.isEmpty()
                ? sigArr.size()
                : (!namesArr.isEmpty() ? namesArr.size() : static_cast<int>(curSet.size()));
            if (slotCount <= 0)
                continue;

            QVector<int> curVec;
            for (int pid : curSet) curVec.append(pid);

            QVector<int> resolved;
            for (int idx = 0; idx < slotCount; ++idx) {
                const QJsonObject sig = (idx < sigArr.size()) ? sigArr[idx].toObject() : QJsonObject{};
                const QString targetName = !sig.value(QStringLiteral("name")).toString().trimmed().isEmpty()
                    ? sig.value(QStringLiteral("name")).toString().trimmed()
                    : ((idx < namesArr.size()) ? namesArr[idx].toString().trimmed() : QString());
                const QString targetNorm = normalizeName(targetName);
                const QString targetLeaf = normalizeName(!sig.value(QStringLiteral("leafName")).toString().trimmed().isEmpty()
                    ? sig.value(QStringLiteral("leafName")).toString().trimmed()
                    : extractLeaf(targetName));
                const bool hasSigGeom = sig.contains(QStringLiteral("cx")) && sig.contains(QStringLiteral("volumeMm3"));
                const QVector3D expC(float(sig.value(QStringLiteral("cx")).toDouble()),
                                     float(sig.value(QStringLiteral("cy")).toDouble()),
                                     float(sig.value(QStringLiteral("cz")).toDouble()));
                const double expVol = sig.value(QStringLiteral("volumeMm3")).toDouble(0.0);

                const bool hasSigBbox = sig.contains(QStringLiteral("bboxCx")) && sig.contains(QStringLiteral("bboxDx"));
                const QVector3D expBc(float(sig.value(QStringLiteral("bboxCx")).toDouble()),
                                      float(sig.value(QStringLiteral("bboxCy")).toDouble()),
                                      float(sig.value(QStringLiteral("bboxCz")).toDouble()));
                const QVector3D expBs(float(sig.value(QStringLiteral("bboxDx")).toDouble()),
                                      float(sig.value(QStringLiteral("bboxDy")).toDouble()),
                                      float(sig.value(QStringLiteral("bboxDz")).toDouble()));

                auto geomMatches = [&](int pid, float tolMm) -> bool {
                    const auto& lp = liveParts.value(pid);
                    if (hasSigBbox) {
                        if (!lp.hasBbox) return false;
                        if ((lp.bboxCenter - expBc).length() > tolMm) return false;
                        if ((lp.bboxSpan - expBs).length() > std::max(1.0f, 0.05f * expBs.length())) return false;
                        return true;
                    }
                    if (hasSigGeom) {
                        if (!lp.hasGeom) return false;
                        if ((lp.centroid - expC).length() > tolMm) return false;
                        if (expVol > 1e-9 && std::abs(lp.volumeMm3 - expVol) > 0.05 * expVol) return false;
                        return true;
                    }
                    if (slotCount == 1) {
                        if (auto* mb = rec.bodies.getData(bodyId)) {
                            if (!mb->getIsCustomMassProps()) {
                                const QVector3D bCom = mb->getCenterOfMass();
                                if (lp.hasGeom)
                                    return (lp.centroid - bCom).length() <= tolMm;
                                if (lp.hasBbox)
                                    return (lp.bboxCenter - bCom).length() <= std::max(tolMm, 0.35f * lp.bboxSpan.length());
                            }
                        }
                    }
                    return true;
                };

                int bestPid = -1;
                // 1) 原 ID 仍有效且几何指纹吻合
                const int origId = sig.contains(QStringLiteral("partId"))
                    ? sig.value(QStringLiteral("partId")).toInt(-1)
                    : ((idx < curVec.size()) ? curVec[idx] : -1);
                if (origId > 0 && leafPartSet.contains(origId) && !claimed.contains(origId) && geomMatches(origId, 0.8f)) {
                    if (targetNorm.isEmpty() || liveParts.value(origId).leafNormName == targetLeaf || hasSigGeom || hasSigBbox)
                        bestPid = origId;
                }
                // 2) 精确名 -> 规范名 -> 装配树叶节点名匹配（带几何指纹校验；仅当任一方缺少几何指纹且名称唯一命中时才允许免几何采纳）
                if (bestPid < 0 && !targetNorm.isEmpty()) {
                    for (int pass = 0; pass < 3 && bestPid < 0; ++pass) {
                        QVector<int> noGeomNameCands;
                        for (int pid : leafPartIds) {
                            if (claimed.contains(pid)) continue;
                            const auto& lp = liveParts.value(pid);
                            const bool nameOk = (pass == 0) ? (lp.exactName == targetName)
                                              : (pass == 1) ? (lp.normName == targetNorm)
                                                            : (!targetLeaf.isEmpty() && lp.leafNormName == targetLeaf);
                            if (!nameOk)
                                continue;
                            if (geomMatches(pid, 1.5f)) {
                                bestPid = pid;
                                break;
                            }
                            if (!(hasSigGeom && lp.hasGeom) && !(hasSigBbox && lp.hasBbox))
                                noGeomNameCands.append(pid);
                        }
                        if (bestPid < 0 && noGeomNameCands.size() == 1)
                            bestPid = noGeomNameCands.front();
                    }
                }
                // 3) 纯几何不变量（B-Rep 体积+质心，或网格包围盒中心+三轴跨度）指纹兜底
                if (bestPid < 0 && hasSigGeom) {
                    float minDist = 0.8f;
                    for (int pid : leafPartIds) {
                        if (claimed.contains(pid)) continue;
                        const auto& lp = liveParts.value(pid);
                        if (!lp.hasGeom) continue;
                        if (expVol > 1e-9 && std::abs(lp.volumeMm3 - expVol) > 0.03 * expVol)
                            continue;
                        const float d = (lp.centroid - expC).length();
                        if (d < minDist) {
                            minDist = d;
                            bestPid = pid;
                        }
                    }
                }
                if (bestPid < 0 && hasSigBbox) {
                    float minDist = 0.8f;
                    for (int pid : leafPartIds) {
                        if (claimed.contains(pid)) continue;
                        const auto& lp = liveParts.value(pid);
                        if (!lp.hasBbox) continue;
                        if ((lp.bboxSpan - expBs).length() > std::max(0.8f, 0.04f * expBs.length()))
                            continue;
                        const float d = (lp.bboxCenter - expBc).length();
                        if (d < minDist) {
                            minDist = d;
                            bestPid = pid;
                        }
                    }
                }
                // 4) 单部件刚体质心兜底
                if (bestPid < 0 && slotCount == 1) {
                    if (auto* mb = rec.bodies.getData(bodyId)) {
                        if (!mb->getIsCustomMassProps()) {
                            const QVector3D bCom = mb->getCenterOfMass();
                            float minDist = 0.5f;
                            for (int pid : leafPartIds) {
                                if (claimed.contains(pid)) continue;
                                const auto& lp = liveParts.value(pid);
                                if (!lp.hasGeom) continue;
                                const float d = (lp.centroid - bCom).length();
                                if (d < minDist) {
                                    minDist = d;
                                    bestPid = pid;
                                }
                            }
                        }
                    }
                }

                if (bestPid > 0 && !resolved.contains(bestPid)) {
                    resolved.append(bestPid);
                    claimed.insert(bestPid);
                }
            }

            if (!resolved.isEmpty() && (resolved != curVec || rec.extDoc.bodyPartBindings.value(bodyId) != resolved)) {
                rec.relationMap.clearMotionRole(Physical_MotionBody, bodyId, Physical_Part, MapRelation_None);
                for (int pid : resolved)
                    rec.relationMap.appendMapRelation({Physical_MotionBody, bodyId}, {Physical_Part, pid}, MapRelation_None);
                rec.extDoc.bodyPartBindings.insert(bodyId, resolved);
                anyChanged = true;
            }
        }

        if (anyChanged) {
            if (rec.jsonBaseline.isEmpty())
                rec.jsonBaseline = exportTypedManagersToJson(model, rec);
            syncRecordToDocument(model, rec);
        }
        return anyChanged;
    }
}
