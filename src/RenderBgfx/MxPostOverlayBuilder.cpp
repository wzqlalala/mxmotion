#include "RenderBgfx/MxPostOverlayTypes.h"
#include "UiMetrics.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QQuaternion>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

namespace MxRender
{
    namespace
    {
        constexpr float kPiF = 3.14159265358979323846f;

        uint32_t packAbgr(int r, int g, int b, int a = 255)
        {
            const uint32_t ur = static_cast<uint32_t>(std::clamp(r, 0, 255));
            const uint32_t ug = static_cast<uint32_t>(std::clamp(g, 0, 255));
            const uint32_t ub = static_cast<uint32_t>(std::clamp(b, 0, 255));
            const uint32_t ua = static_cast<uint32_t>(std::clamp(a, 0, 255));
            return (ua << 24) | (ub << 16) | (ug << 8) | ur;
        }

        uint32_t packQColor(const QColor& c, int alphaOverride = -1)
        {
            return packAbgr(c.red(), c.green(), c.blue(), alphaOverride >= 0 ? alphaOverride : c.alpha());
        }

        QColor lerpColorStops(double t, const std::pair<double, QColor>* stops, int count)
        {
            const double u = std::clamp(t, 0.0, 1.0);
            if (u <= stops[0].first)
                return stops[0].second;
            for (int i = 1; i < count; ++i)
            {
                if (u <= stops[i].first)
                {
                    const double span = std::max(1.0e-9, stops[i].first - stops[i - 1].first);
                    const double a = (u - stops[i - 1].first) / span;
                    const QColor& c0 = stops[i - 1].second;
                    const QColor& c1 = stops[i].second;
                    return QColor(
                        static_cast<int>(std::lround((1.0 - a) * c0.red()   + a * c1.red())),
                        static_cast<int>(std::lround((1.0 - a) * c0.green() + a * c1.green())),
                        static_cast<int>(std::lround((1.0 - a) * c0.blue()  + a * c1.blue())));
                }
            }
            return stops[count - 1].second;
        }

        void buildOrthonormalBasis(const QVector3D& axis, QVector3D& outU, QVector3D& outV)
        {
            QVector3D n = axis.lengthSquared() > 1.0e-8f ? axis.normalized() : QVector3D(0.0f, 0.0f, 1.0f);
            const QVector3D helper = (std::abs(n.z()) < 0.85f) ? QVector3D(0.0f, 0.0f, 1.0f) : QVector3D(1.0f, 0.0f, 0.0f);
            outU = QVector3D::crossProduct(helper, n).normalized();
            outV = QVector3D::crossProduct(n, outU).normalized();
        }

        void pushLine(std::vector<MxGeo::RenderEdgeVertex>& out,
                      const QVector3D& a,
                      const QVector3D& b,
                      uint32_t abgr)
        {
            out.push_back({a.x(), a.y(), a.z(), abgr, 0.0f, 0.0f});
            out.push_back({b.x(), b.y(), b.z(), abgr, 1.0f, 0.0f});
        }

        void pushSolidTri(std::vector<MxGeo::RenderSolidVertex>& out,
                          const QVector3D& a,
                          const QVector3D& b,
                          const QVector3D& c,
                          uint32_t abgr)
        {
            QVector3D n = QVector3D::crossProduct(b - a, c - a);
            if (n.lengthSquared() <= 1.0e-12f)
                return;
            n.normalize();
            out.push_back({a.x(), a.y(), a.z(), n.x(), n.y(), n.z(), abgr, 0.0f, 0.0f});
            out.push_back({b.x(), b.y(), b.z(), n.x(), n.y(), n.z(), abgr, 0.0f, 0.0f});
            out.push_back({c.x(), c.y(), c.z(), n.x(), n.y(), n.z(), abgr, 0.0f, 0.0f});
        }

        void appendCylinderSolid(std::vector<MxGeo::RenderSolidVertex>& out,
                                 const QVector3D& p0,
                                 const QVector3D& p1,
                                 float radius,
                                 uint32_t abgr,
                                 int slices = 14)
        {
            const QVector3D d = p1 - p0;
            const float len = d.length();
            if (len <= 1.0e-5f || radius <= 1.0e-5f)
                return;
            const QVector3D axis = d / len;
            QVector3D u, v;
            buildOrthonormalBasis(axis, u, v);

            for (int i = 0; i < slices; ++i)
            {
                const float a0 = (2.0f * kPiF * static_cast<float>(i)) / static_cast<float>(slices);
                const float a1 = (2.0f * kPiF * static_cast<float>(i + 1)) / static_cast<float>(slices);
                const QVector3D r0 = (std::cos(a0) * u + std::sin(a0) * v) * radius;
                const QVector3D r1 = (std::cos(a1) * u + std::sin(a1) * v) * radius;

                const QVector3D b0 = p0 + r0;
                const QVector3D b1 = p0 + r1;
                const QVector3D t0 = p1 + r0;
                const QVector3D t1 = p1 + r1;
                pushSolidTri(out, b0, b1, t1, abgr);
                pushSolidTri(out, b0, t1, t0, abgr);
                pushSolidTri(out, p0, b1, b0, abgr);
                pushSolidTri(out, p1, t0, t1, abgr);
            }
        }

        void appendConeSolid(std::vector<MxGeo::RenderSolidVertex>& out,
                             const QVector3D& baseCenter,
                             const QVector3D& tip,
                             float baseRadius,
                             uint32_t abgr,
                             int slices = 14)
        {
            const QVector3D d = tip - baseCenter;
            if (d.lengthSquared() <= 1.0e-8f || baseRadius <= 1.0e-5f)
                return;
            QVector3D u, v;
            buildOrthonormalBasis(d.normalized(), u, v);
            for (int i = 0; i < slices; ++i)
            {
                const float a0 = (2.0f * kPiF * static_cast<float>(i)) / static_cast<float>(slices);
                const float a1 = (2.0f * kPiF * static_cast<float>(i + 1)) / static_cast<float>(slices);
                const QVector3D b0 = baseCenter + (std::cos(a0) * u + std::sin(a0) * v) * baseRadius;
                const QVector3D b1 = baseCenter + (std::cos(a1) * u + std::sin(a1) * v) * baseRadius;
                pushSolidTri(out, b0, b1, tip, abgr);
                pushSolidTri(out, baseCenter, b1, b0, abgr);
            }
        }

        void appendOctaBeacon(std::vector<MxGeo::RenderSolidVertex>& out,
                              const QVector3D& c,
                              float r,
                              uint32_t abgr)
        {
            const QVector3D px = c + QVector3D( r, 0, 0), nx = c + QVector3D(-r, 0, 0);
            const QVector3D py = c + QVector3D(0,  r, 0), ny = c + QVector3D(0, -r, 0);
            const QVector3D pz = c + QVector3D(0, 0,  r), nz = c + QVector3D(0, 0, -r);
            pushSolidTri(out, px, py, pz, abgr);
            pushSolidTri(out, py, nx, pz, abgr);
            pushSolidTri(out, nx, ny, pz, abgr);
            pushSolidTri(out, ny, px, pz, abgr);
            pushSolidTri(out, py, px, nz, abgr);
            pushSolidTri(out, nx, py, nz, abgr);
            pushSolidTri(out, ny, nx, nz, abgr);
            pushSolidTri(out, px, ny, nz, abgr);
        }

        QString formatEngineeringTick(double val)
        {
            const double av = std::abs(val);
            if (av == 0.0 || av < 1.0e-12)
                return QStringLiteral("0.00");
            if (av >= 1.0e4 || av < 1.0e-2)
                return QString::number(val, 'e', 2);
            if (av >= 100.0)
                return QString::number(val, 'f', 1);
            if (av >= 10.0)
                return QString::number(val, 'f', 2);
            return QString::number(val, 'f', 3);
        }
    }

    QColor sampleContourColormap(double t01,
                                 ContourColormapKind kind,
                                 bool discreteBands,
                                 int bandCount)
    {
        double u = std::clamp(t01, 0.0, 1.0);
        if (discreteBands && bandCount >= 2)
        {
            const int b = std::clamp(static_cast<int>(std::floor(u * bandCount)), 0, bandCount - 1);
            u = static_cast<double>(b) / static_cast<double>(bandCount - 1);
        }

        switch (kind)
        {
        case ContourColormapKind::CaeRainbow:
        {
            static const std::pair<double, QColor> kStops[] = {
                {0.00, QColor( 24,  62, 214)}, // 深宝蓝
                {0.20, QColor( 16, 166, 236)}, // 工程青蓝
                {0.42, QColor( 28, 198, 114)}, // 翠绿
                {0.64, QColor(238, 214,  34)}, // 柠檬黄
                {0.84, QColor(246, 128,  24)}, // 亮橙
                {1.00, QColor(218,  28,  36)}  // 峰值鲜红
            };
            return lerpColorStops(u, kStops, 6);
        }
        case ContourColormapKind::Turbo:
        {
            static const std::pair<double, QColor> kStops[] = {
                {0.00, QColor( 48,  18,  59)},
                {0.20, QColor( 65, 119, 246)},
                {0.42, QColor( 27, 218, 178)},
                {0.64, QColor(186, 238,  54)},
                {0.84, QColor(251, 132,  35)},
                {1.00, QColor(156,  18,  16)}
            };
            return lerpColorStops(u, kStops, 6);
        }
        case ContourColormapKind::Viridis:
        {
            static const std::pair<double, QColor> kStops[] = {
                {0.00, QColor( 68,   1,  84)},
                {0.25, QColor( 59,  82, 139)},
                {0.50, QColor( 33, 145, 140)},
                {0.75, QColor( 94, 201,  98)},
                {1.00, QColor(253, 231,  37)}
            };
            return lerpColorStops(u, kStops, 5);
        }
        case ContourColormapKind::MeshQuality:
        {
            static const std::pair<double, QColor> kStops[] = {
                {0.00, QColor(220,  38,  38)},
                {0.28, QColor(245, 140,  18)},
                {0.55, QColor(230, 210,  38)},
                {1.00, QColor( 34, 197, 106)}
            };
            return lerpColorStops(u, kStops, 4);
        }
        case ContourColormapKind::CoolWarm:
        default:
        {
            static const std::pair<double, QColor> kStops[] = {
                {0.00, QColor( 42,  82, 198)},
                {0.25, QColor(118, 164, 235)},
                {0.50, QColor(236, 238, 242)},
                {0.75, QColor(240, 144, 108)},
                {1.00, QColor(196,  34,  42)}
            };
            return lerpColorStops(u, kStops, 5);
        }
        }
    }

    uint64_t ContourLegendHudState::contentHash(bool darkTheme, int targetHeightPx) const
    {
        uint64_t h = 14695981039346656037ULL;
        auto mix = [&](uint64_t v) {
            h ^= v;
            h *= 1099511628211ULL;
        };
        mix(visible ? 1ULL : 0ULL);
        mix(darkTheme ? 1ULL : 0ULL);
        mix(static_cast<uint64_t>(targetHeightPx));
        mix(static_cast<uint64_t>(colormap));
        mix(discreteBands ? 1ULL : 0ULL);
        mix(static_cast<uint64_t>(bandCount));
        uint32_t bMin = 0, bMax = 0;
        std::memcpy(&bMin, &minValue, sizeof(float));
        std::memcpy(&bMax, &maxValue, sizeof(float));
        mix(bMin);
        mix(bMax);
        mix(qHash(quantityTitle));
        mix(qHash(unitText));
        mix(qHash(timeStepBanner));
        mix(qHash(hotspotBanner));
        return h;
    }

    void MxPostOverlayBuilder::buildDeformedContourPrimitives(
        const std::vector<float>& deformedWorldXyz,
        const std::vector<float>& nodalScalars,
        const std::vector<int>& tetrahedraFlat,
        const std::vector<int>& surfaceTrisFlat,
        float minScalar,
        float maxScalar,
        ContourColormapKind colormap,
        bool discreteBands,
        int bandCount,
        bool sectionEnabled,
        const QVector3D& sectionNormal,
        float sectionOffset,
        bool generateWireframe,
        std::vector<MxGeo::RenderSolidVertex>& outSolidTris,
        std::vector<MxGeo::RenderEdgeVertex>& outWireLines,
        bool suppressInternalWireframe,QColor uniformSurface)
    {
        const int nNodes = static_cast<int>(deformedWorldXyz.size() / 3);
        if (nNodes < 3 || (!uniformSurface.isValid() && static_cast<int>(nodalScalars.size()) < nNodes))
            return;

        const double span = std::max(1.0e-9, static_cast<double>(maxScalar - minScalar));
        std::vector<uint32_t> nodeColors(static_cast<std::size_t>(nNodes));
        if (uniformSurface.isValid())
            std::fill(nodeColors.begin(),nodeColors.end(),packQColor(uniformSurface));
        else for (int i = 0; i < nNodes; ++i)
        {
            const double t = (static_cast<double>(nodalScalars[static_cast<std::size_t>(i)]) - minScalar) / span;
            nodeColors[static_cast<std::size_t>(i)] = packQColor(
                sampleContourColormap(t, colormap, discreteBands, bandCount));
        }

        auto nodePos = [&](int idx) -> QVector3D {
            const std::size_t i3 = 3 * static_cast<std::size_t>(idx);
            return QVector3D(deformedWorldXyz[i3 + 0], deformedWorldXyz[i3 + 1], deformedWorldXyz[i3 + 2]);
        };

        // 提取需要绘制的外表面三角形（若启用实时剖切，采用整四面体锯齿保留并显露内部剖断面！）
        std::vector<std::array<int, 3>> drawTris;
        const std::size_t nTets = tetrahedraFlat.size() / 4;
        if (nTets > 0 && (sectionEnabled || surfaceTrisFlat.size() < 3))
        {
            const QVector3D secN = sectionNormal.normalized();
            std::map<std::array<int, 3>, std::array<int, 4>> boundaryCounter; // sorted {a,b,c} -> {orig0,orig1,orig2, count}

            for (std::size_t t = 0; t < nTets; ++t)
            {
                const int v[4] = {
                    tetrahedraFlat[4 * t + 0],
                    tetrahedraFlat[4 * t + 1],
                    tetrahedraFlat[4 * t + 2],
                    tetrahedraFlat[4 * t + 3]
                };
                if (v[0] < 0 || v[1] < 0 || v[2] < 0 || v[3] < 0 ||
                    v[0] >= nNodes || v[1] >= nNodes || v[2] >= nNodes || v[3] >= nNodes)
                {
                    continue;
                }

                if (sectionEnabled)
                {
                    const QVector3D c = 0.25f * (nodePos(v[0]) + nodePos(v[1]) + nodePos(v[2]) + nodePos(v[3]));
                    if (QVector3D::dotProduct(secN, c) > sectionOffset)
                        continue;
                }

                // 标准正体积四面体的 4 个朝外边界面
                static constexpr int kFaces[4][3] = {
                    {0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {2, 0, 3}
                };
                for (int f = 0; f < 4; ++f)
                {
                    const int a = v[kFaces[f][0]];
                    const int b = v[kFaces[f][1]];
                    const int c = v[kFaces[f][2]];
                    std::array<int, 3> key{a, b, c};
                    std::sort(key.begin(), key.end());
                    auto it = boundaryCounter.find(key);
                    if (it == boundaryCounter.end())
                        boundaryCounter.emplace(key, std::array<int, 4>{a, b, c, 1});
                    else
                        it->second[3] += 1;
                }
            }

            drawTris.reserve(boundaryCounter.size() / 2 + 16);
            for (const auto& kv : boundaryCounter)
            {
                if (kv.second[3] == 1)
                    drawTris.push_back({kv.second[0], kv.second[1], kv.second[2]});
            }
        }
        else
        {
            const std::size_t nSurf = surfaceTrisFlat.size() / 3;
            drawTris.reserve(nSurf);
            for (std::size_t s = 0; s < nSurf; ++s)
            {
                const int a = surfaceTrisFlat[3 * s + 0];
                const int b = surfaceTrisFlat[3 * s + 1];
                const int c = surfaceTrisFlat[3 * s + 2];
                if (a >= 0 && b >= 0 && c >= 0 && a < nNodes && b < nNodes && c < nNodes)
                    drawTris.push_back({a, b, c});
            }
        }

        // 计算变形后表面平滑顶点法向（保留折痕边锐利度的面积加权法向）
        std::vector<QVector3D> smoothNormals(static_cast<std::size_t>(nNodes), QVector3D(0, 0, 0));
        for (const auto& tri : drawTris)
        {
            const QVector3D p0 = nodePos(tri[0]);
            const QVector3D p1 = nodePos(tri[1]);
            const QVector3D p2 = nodePos(tri[2]);
            const QVector3D fn = QVector3D::crossProduct(p1 - p0, p2 - p0);
            smoothNormals[static_cast<std::size_t>(tri[0])] += fn;
            smoothNormals[static_cast<std::size_t>(tri[1])] += fn;
            smoothNormals[static_cast<std::size_t>(tri[2])] += fn;
        }
        for (auto& n : smoothNormals)
        {
            if (n.lengthSquared() > 1.0e-12f)
                n.normalize();
            else
                n = QVector3D(0.0f, 0.0f, 1.0f);
        }

        // 统计变形表面无向边二面角，自动区分几何折痕/剖面边界 (state=2) 与平滑曲面内部单元边 (state=1)
        struct DefEdgeInfo
        {
            uint8_t count = 0;
            bool isCrease = false;
            QVector3D firstN;
        };
        std::map<std::pair<int, int>, DefEdgeInfo> defEdges;
        auto makeDefEdgeKey = [](int u, int v) -> std::pair<int, int> {
            return (u < v) ? std::make_pair(u, v) : std::make_pair(v, u);
        };
        if (generateWireframe)
        {
            for (const auto& tri : drawTris)
            {
                QVector3D fn = QVector3D::crossProduct(nodePos(tri[1]) - nodePos(tri[0]), nodePos(tri[2]) - nodePos(tri[0]));
                if (fn.lengthSquared() <= 1.0e-12f)
                    continue;
                fn.normalize();
                const int pairs[3][2] = {{tri[0], tri[1]}, {tri[1], tri[2]}, {tri[2], tri[0]}};
                for (const auto& pr : pairs)
                {
                    auto& ei = defEdges[makeDefEdgeKey(pr[0], pr[1])];
                    if (ei.count == 0)
                        ei.firstN = fn;
                    else if (QVector3D::dotProduct(ei.firstN, fn) < 0.85f)
                        ei.isCrease = true;
                    if (ei.count < 250) ++ei.count;
                }
            }
        }

        auto classifyDefEdge = [&](int u, int v) -> uint32_t {
            if (!generateWireframe)
                return 0u;
            auto it = defEdges.find(makeDefEdgeKey(u, v));
            if (it == defEdges.end())
                return suppressInternalWireframe ? 0u : 1u;
            if (it->second.count == 1 || it->second.isCrease)
                return 2u;
            return suppressInternalWireframe ? 0u : 1u;
        };

        outSolidTris.reserve(outSolidTris.size() + drawTris.size() * 3);
        (void)outWireLines;

        for (const auto& tri : drawTris)
        {
            const QVector3D p[3] = {nodePos(tri[0]), nodePos(tri[1]), nodePos(tri[2])};
            QVector3D faceN = QVector3D::crossProduct(p[1] - p[0], p[2] - p[0]);
            if (faceN.lengthSquared() <= 1.0e-12f)
                continue;
            faceN.normalize();

            const uint32_t s12 = classifyDefEdge(tri[1], tri[2]);
            const uint32_t s20 = classifyDefEdge(tri[2], tri[0]);
            const uint32_t s01 = classifyDefEdge(tri[0], tri[1]);
            const float mBase  = static_cast<float>((s12 & 3u) + ((s20 & 3u) << 2) + ((s01 & 3u) << 4)) * 4.0f;
            const float baryU[3] = {mBase + 1.0f, mBase + 0.0f, mBase + 0.0f};
            const float baryV[3] = {0.0f, 1.0f, 0.0f};

            for (int k = 0; k < 3; ++k)
            {
                const int vi = tri[static_cast<std::size_t>(k)];
                QVector3D vn = smoothNormals[static_cast<std::size_t>(vi)];
                // 若折角大于 38°，采用面法向避免棱边假黑影
                if (QVector3D::dotProduct(vn, faceN) < 0.78f)
                    vn = faceN;
                else
                    vn = (vn * 0.88f + faceN * 0.12f).normalized();
                outSolidTris.push_back({
                    p[k].x(), p[k].y(), p[k].z(),
                    vn.x(), vn.y(), vn.z(),
                    nodeColors[static_cast<std::size_t>(vi)],
                    baryU[k], baryV[k]
                });
            }
        }
    }

    void MxPostOverlayBuilder::buildMultibodySymbolPrimitives(
        const UnifiedPostRenderState& state,
        std::vector<MxGeo::RenderSolidVertex>& outSolidTris,
        std::vector<MxGeo::RenderEdgeVertex>& outEdgeLines,
        const QVector3D& cameraEyeWorld,
        std::vector<MxGeo::RenderSolidVertex>* cableSurfaces)
    {
        if (!state.showMultibodySymbols &&
            state.jointGlyphs.empty() &&
            state.spanGlyphs.empty() &&
            state.cableRoutes.empty() &&
            state.pulleyCables.empty() &&
            state.trajectories.empty() &&
            state.deformedFlexBatches.empty() &&
            !state.clearanceOverlay.active)
        {
            return;
        }

        constexpr float kEps = 1.0e-12f;

        // 严格对齐原版 mMotionJointSymbolHelper::buildOrthonormalBasis（右手正交基 u × v = +n）
        auto buildRightHandBasis = [](const QVector3D& rawAxis, QVector3D& outU, QVector3D& outV) -> QVector3D {
            QVector3D n = rawAxis;
            if (n.lengthSquared() < 1.0e-12f)
                n = QVector3D(0.0f, 0.0f, 1.0f);
            else
                n.normalize();
            const QVector3D ref = (std::abs(n.x()) < 0.9f) ? QVector3D(1.0f, 0.0f, 0.0f) : QVector3D(0.0f, 1.0f, 0.0f);
            outU = QVector3D::crossProduct(ref, n);
            if (outU.lengthSquared() < 1.0e-12f)
                outU = QVector3D(0.0f, 1.0f, 0.0f);
            outU.normalize();
            outV = QVector3D::crossProduct(n, outU);
            outV.normalize();
            if (QVector3D::dotProduct(QVector3D::crossProduct(outU, outV), n) < 0.0f)
                outV = -outV;
            return n;
        };

        auto addLine = [&](const QVector3D& a, const QVector3D& b, uint32_t col) {
            pushLine(outEdgeLines, a, b, col);
        };

        auto addCircleUV = [&](const QVector3D& center,
                               const QVector3D& u,
                               const QVector3D& v,
                               float radius,
                               uint32_t col,
                               int segments = 36) {
            QVector3D prev = center + u * radius;
            for (int i = 1; i <= segments; ++i)
            {
                const float ang = 2.0f * kPiF * static_cast<float>(i) / static_cast<float>(segments);
                const QVector3D cur = center + u * (radius * std::cos(ang)) + v * (radius * std::sin(ang));
                addLine(prev, cur, col);
                prev = cur;
            }
        };

        auto addCircleNormal = [&](const QVector3D& center,
                                   const QVector3D& normal,
                                   float radius,
                                   uint32_t col,
                                   int segments = 24) {
            QVector3D cu, cv;
            buildRightHandBasis(normal, cu, cv);
            addCircleUV(center, cu, cv, radius, col, segments);
        };

        // 1:1 原版 append3DConeArrowHead（0.85 alpha 圆锥面片 + 底圆与间隔母线线框）
        auto appendOrigConeHead = [&](const QVector3D& tipPos,
                                      const QVector3D& dirUnit,
                                      const QVector3D& ortho1,
                                      const QVector3D& ortho2,
                                      float headLen,
                                      float headRadius,
                                      uint32_t lineCol,
                                      uint32_t faceCol,
                                      int segments = 8) {
            const QVector3D baseCenter = tipPos - dirUnit * headLen;
            std::vector<QVector3D> rim(static_cast<std::size_t>(segments));
            for (int i = 0; i < segments; ++i)
            {
                const float ang = 2.0f * kPiF * static_cast<float>(i) / static_cast<float>(segments);
                rim[static_cast<std::size_t>(i)] = baseCenter
                    + ortho1 * (headRadius * std::cos(ang))
                    + ortho2 * (headRadius * std::sin(ang));
            }
            for (int i = 0; i < segments; ++i)
            {
                const QVector3D& curr = rim[static_cast<std::size_t>(i)];
                const QVector3D& next = rim[static_cast<std::size_t>((i + 1) % segments)];
                addLine(curr, next, lineCol);
                if (i % 2 == 0)
                    addLine(tipPos, curr, lineCol);
                pushSolidTri(outSolidTris, tipPos, curr, next, faceCol);
            }
        };

        // 1:1 原版 appendRightHandRotationArcArrow（25°..310° 起点短刻度线 + 右手螺旋圆弧 + 3D 圆锥箭头）
        auto appendOrigRightHandArcArrow = [&](const QVector3D& arcCenter,
                                               const QVector3D& nAxis,
                                               const QVector3D& u,
                                               const QVector3D& v,
                                               float radius,
                                               float headLen,
                                               float headRadius,
                                               uint32_t lineCol,
                                               uint32_t faceCol,
                                               int arcSegments = 28) {
            const float startRad = 25.0f * kPiF / 180.0f;
            const float endRad   = 310.0f * kPiF / 180.0f;

            const QVector3D rStart = u * std::cos(startRad) + v * std::sin(startRad);
            addLine(arcCenter + rStart * (radius * 0.88f), arcCenter + rStart * (radius * 1.12f), lineCol);

            QVector3D prev = arcCenter + rStart * radius;
            for (int i = 1; i <= arcSegments; ++i)
            {
                const float t = static_cast<float>(i) / static_cast<float>(arcSegments);
                const float theta = startRad + (endRad - startRad) * t;
                const QVector3D cur = arcCenter + u * (radius * std::cos(theta)) + v * (radius * std::sin(theta));
                addLine(prev, cur, lineCol);
                prev = cur;
            }

            const QVector3D rEnd = (u * std::cos(endRad) + v * std::sin(endRad)).normalized();
            const QVector3D tEnd = QVector3D::crossProduct(nAxis, rEnd).normalized();
            const QVector3D endPt = arcCenter + rEnd * radius;
            appendOrigConeHead(endPt + tEnd * (headLen * 0.75f), tEnd, rEnd, nAxis, headLen, headRadius, lineCol, faceCol);
        };

        // 原版精确工程配色常量
        const uint32_t kJointBrownLine = packAbgr(153, 115, 0, 255);
        const uint32_t kJointBrownFace = packAbgr(153, 115, 0, 217); // 0.85 alpha
        const uint32_t kJointGoldLine  = packAbgr(204, 153, 0, 255);
        const uint32_t kDriveBlueLine  = packAbgr(0, 120, 255, 255);
        const uint32_t kDriveBlueFace  = packAbgr(0, 120, 255, 217);
        const uint32_t kSpringBlueLine = packAbgr(0, 128, 255, 255);
        const uint32_t kTorsionOrgLine = packAbgr(255, 128, 0, 255);
        const uint32_t kGravityOrgLine = packAbgr(230, 95, 0, 255);
        const uint32_t kGravityOrgFace = packAbgr(230, 95, 0, 217);

        // =====================================================================
        // 1. 全部 17 种运动副/几何约束 + 齿轮/齿条/绳索耦合副 + 旋转/平动驱动 + 关节拉压/扭转弹簧 + 衬套 + 重力 "G" + 标记点
        // =====================================================================
        for (const auto& j : state.jointGlyphs)
        {
            // 动画回放关闭多体符号时，仅保留显式开启的虚拟应变片三维探针，隐藏其余运动副/驱动/弹簧/重力/标记点符号
            if (!state.showMultibodySymbols && j.kind != JointGlyph3D::Kind::StrainProbe)
                continue;

            const float s = std::max(0.05f, j.scaleMm);
            const QVector3D origin = j.originWorld;
            QVector3D u, v;
            const QVector3D nAxis = buildRightHandBasis(j.axisWorld, u, v);

            switch (j.kind)
            {
            case JointGlyph3D::Kind::Fixed:
            {
                // 1:1 原版 buildFixedSymbol：中心 40 段圆 + 底部解析切线 + 顶部 X 延长三角框 + 左右各 6 根法向剖面线
                const float R = s * 0.45f;
                const float W = s * 1.1f;
                const float H_top = s * 0.9f;
                const float H_drop = s * 0.15f;

                const QVector3D P_top   = origin + v * H_top;
                const QVector3D P_left  = origin - u * W - v * H_drop;
                const QVector3D P_right = origin + u * W - v * H_drop;

                addCircleUV(origin, u, v, R, kJointBrownLine, 40);

                auto getBottomTangent = [&](const QVector3D& P) -> QVector3D {
                    const QVector3D CP = P - origin;
                    const float px = QVector3D::dotProduct(CP, u);
                    const float py = QVector3D::dotProduct(CP, v);
                    const float d2 = px * px + py * py;
                    const float R2 = R * R;
                    if (d2 <= R2) return origin - v * R;
                    const float L = std::sqrt(d2 - R2);
                    const float tx1 = (R2 * px + R * L * py) / d2;
                    const float ty1 = (R2 * py - R * L * px) / d2;
                    const float tx2 = (R2 * px - R * L * py) / d2;
                    const float ty2 = (R2 * py + R * L * px) / d2;
                    return (ty1 < ty2) ? (origin + u * tx1 + v * ty1) : (origin + u * tx2 + v * ty2);
                };

                const QVector3D T_left  = getBottomTangent(P_left);
                const QVector3D T_right = getBottomTangent(P_right);
                const float ext = s * 0.18f;

                const QVector3D dirTL = (P_top - P_left).normalized();
                addLine(P_left - dirTL * ext, P_top + dirTL * ext, kJointBrownLine);
                const QVector3D dirTR = (P_top - P_right).normalized();
                addLine(P_right - dirTR * ext, P_top + dirTR * ext, kJointBrownLine);

                const QVector3D dirBL = (P_left - T_left).normalized();
                addLine(T_left, P_left + dirBL * ext, kJointBrownLine);
                const QVector3D dirBR = (P_right - T_right).normalized();
                addLine(T_right, P_right + dirBR * ext, kJointBrownLine);

                const int hatchCount = 6;
                const float hatchLen = s * 0.4f;
                const QVector3D E_L = P_top - P_left;
                const QVector3D N_L = (u * (-QVector3D::dotProduct(E_L, v)) + v * QVector3D::dotProduct(E_L, u)).normalized();
                for (int i = 1; i <= hatchCount; ++i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(hatchCount + 1);
                    const QVector3D base = P_left + E_L * t;
                    addLine(base, base + N_L * hatchLen, kJointBrownLine);
                }
                const QVector3D E_R = P_top - P_right;
                const QVector3D N_R = (u * QVector3D::dotProduct(E_R, v) + v * (-QVector3D::dotProduct(E_R, u))).normalized();
                for (int i = 1; i <= hatchCount; ++i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(hatchCount + 1);
                    const QVector3D base = P_right + E_R * t;
                    addLine(base, base + N_R * hatchLen, kJointBrownLine);
                }
                break;
            }
            case JointGlyph3D::Kind::Cylindrical:
            {
                // 1:1 原版 buildCylindricalSymbol：中心轴 + 内侧导轨圆柱 + 外侧滑动套筒 + 轴向箭头 + 右手旋转圆弧箭头
                const float axisHalfL = s * 1.5f;
                addLine(origin - nAxis * axisHalfL, origin + nAxis * axisHalfL, kJointBrownLine);

                const float rIn = s * 0.15f;
                const float hIn = s * 1.1f;
                const QVector3D topIn = origin + nAxis * hIn;
                const QVector3D botIn = origin - nAxis * hIn;
                addCircleUV(topIn, u, v, rIn, kJointBrownLine, 36);
                addCircleUV(botIn, u, v, rIn, kJointBrownLine, 36);
                addLine(topIn + u * rIn, botIn + u * rIn, kJointBrownLine);
                addLine(topIn - u * rIn, botIn - u * rIn, kJointBrownLine);

                const float rOut = s * 0.45f;
                const float hOut = s * 0.6f;
                const QVector3D topOut = origin + nAxis * hOut;
                const QVector3D botOut = origin - nAxis * hOut;
                addCircleUV(topOut, u, v, rOut, kJointBrownLine, 36);
                addCircleUV(botOut, u, v, rOut, kJointBrownLine, 36);
                addLine(topOut + u * rOut, botOut + u * rOut, kJointBrownLine);
                addLine(topOut - u * rOut, botOut - u * rOut, kJointBrownLine);
                addLine(topOut + v * rOut, botOut + v * rOut, kJointBrownLine);
                addLine(topOut - v * rOut, botOut - v * rOut, kJointBrownLine);

                appendOrigConeHead(origin + nAxis * (axisHalfL + s * 0.24f), nAxis, u, v,
                                   s * 0.24f, s * 0.09f, kJointBrownLine, kJointBrownFace);
                appendOrigRightHandArcArrow(topOut + nAxis * (s * 0.14f), nAxis, u, v,
                                            rOut * 1.25f, s * 0.20f, s * 0.08f, kJointBrownLine, kJointBrownFace);
                break;
            }
            case JointGlyph3D::Kind::Prismatic:
            {
                // 1:1 原版 buildTranslationalSymbol：12 棱修长方柱 + 中心轴与 +axis 圆锥箭头
                const float halfH = s * 1.2f;
                const float halfW = s * 0.35f;
                const QVector3D topCenter = origin + nAxis * halfH;
                const QVector3D botCenter = origin - nAxis * halfH;
                const QVector3D tc[4] = {
                    topCenter + u * halfW + v * halfW,
                    topCenter - u * halfW + v * halfW,
                    topCenter - u * halfW - v * halfW,
                    topCenter + u * halfW - v * halfW
                };
                const QVector3D bc[4] = {
                    botCenter + u * halfW + v * halfW,
                    botCenter - u * halfW + v * halfW,
                    botCenter - u * halfW - v * halfW,
                    botCenter + u * halfW - v * halfW
                };
                for (int i = 0; i < 4; ++i)
                {
                    addLine(tc[i], tc[(i + 1) % 4], kJointBrownLine);
                    addLine(bc[i], bc[(i + 1) % 4], kJointBrownLine);
                    addLine(tc[i], bc[i], kJointBrownLine);
                }
                const QVector3D shaftEnd = topCenter + nAxis * (s * 0.36f);
                addLine(botCenter - nAxis * (s * 0.20f), shaftEnd, kJointBrownLine);
                appendOrigConeHead(shaftEnd + nAxis * (s * 0.24f), nAxis, u, v,
                                   s * 0.24f, s * 0.095f, kJointBrownLine, kJointBrownFace);
                break;
            }
            case JointGlyph3D::Kind::Screw:
            {
                // 1:1 原版 buildScrewSymbol：4 圈 3D 螺旋螺纹 + 上下基准圆 + 左右包络线 + 轴向箭头 + 右手旋转圆弧箭头
                const float R = s * 0.35f;
                const float halfH = s * 1.0f;
                addLine(origin - nAxis * (halfH * 1.2f), origin + nAxis * (halfH * 1.2f), kJointBrownLine);

                const int turns = 4;
                const int totalSegs = turns * 36;
                QVector3D prev = origin - nAxis * halfH + u * R;
                for (int i = 1; i <= totalSegs; ++i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(totalSegs);
                    const float theta = static_cast<float>(turns) * 2.0f * kPiF * t;
                    const float curH = -halfH + 2.0f * halfH * t;
                    const QVector3D cur = origin + nAxis * curH + u * (R * std::cos(theta)) + v * (R * std::sin(theta));
                    addLine(prev, cur, kJointBrownLine);
                    prev = cur;
                }
                addCircleUV(origin + nAxis * halfH, u, v, R, kJointBrownLine, 36);
                addCircleUV(origin - nAxis * halfH, u, v, R, kJointBrownLine, 36);
                addLine(origin - nAxis * halfH - u * R, origin + nAxis * halfH - u * R, kJointBrownLine);
                addLine(origin - nAxis * halfH + u * R, origin + nAxis * halfH + u * R, kJointBrownLine);

                appendOrigConeHead(origin + nAxis * (halfH * 1.2f + s * 0.24f), nAxis, u, v,
                                   s * 0.24f, s * 0.09f, kJointBrownLine, kJointBrownFace);
                appendOrigRightHandArcArrow(origin + nAxis * (halfH * 1.06f), nAxis, u, v,
                                            R * 1.32f, s * 0.20f, s * 0.08f, kJointBrownLine, kJointBrownFace);
                break;
            }
            case JointGlyph3D::Kind::Revolute:
            {
                // 1:1 原版 buildRevoluteSymbol：上下 40 段正圆 + 8 根垂直母线 + +axis 轴箭头 + 右手定则旋转圆弧箭头
                const float R = s * 0.45f;
                const float halfH = s * 0.8f;
                const QVector3D topCenter = origin + nAxis * halfH;
                const QVector3D botCenter = origin - nAxis * halfH;

                addCircleUV(topCenter, u, v, R, kJointBrownLine, 40);
                addCircleUV(botCenter, u, v, R, kJointBrownLine, 40);
                for (int i = 0; i < 8; ++i)
                {
                    const float theta = 2.0f * kPiF * static_cast<float>(i) / 8.0f;
                    const QVector3D radial = u * (R * std::cos(theta)) + v * (R * std::sin(theta));
                    addLine(topCenter + radial, botCenter + radial, kJointBrownLine);
                }
                const QVector3D shaftStart = botCenter - nAxis * (s * 0.22f);
                const QVector3D shaftEnd   = topCenter + nAxis * (s * 0.42f);
                addLine(shaftStart, shaftEnd, kJointBrownLine);
                appendOrigConeHead(shaftEnd + nAxis * (s * 0.25f), nAxis, u, v,
                                   s * 0.25f, s * 0.095f, kJointBrownLine, kJointBrownFace);
                appendOrigRightHandArcArrow(topCenter + nAxis * (s * 0.14f), nAxis, u, v,
                                            R * 1.28f, s * 0.22f, s * 0.085f, kJointBrownLine, kJointBrownFace);
                break;
            }
            case JointGlyph3D::Kind::Spherical:
            {
                // 1:1 原版 buildSphericalSymbol：三个互相正交的 36 段圆环
                const float R = s * 0.6f;
                addCircleUV(origin, u, v, R, kJointBrownLine, 36);
                addCircleUV(origin, nAxis, u, R, kJointBrownLine, 36);
                addCircleUV(origin, v, nAxis, R, kJointBrownLine, 36);
                break;
            }
            case JointGlyph3D::Kind::PointPlane:
            {
                // 1:1 原版 buildPointOnPlaneSymbol
                const float pw = s * 0.95f;
                const float ph = s * 0.62f;
                const float ptR = s * 0.11f;
                const float nLen = s * 0.75f;
                const float aLen = s * 0.16f;
                const float aWid = s * 0.09f;

                const QVector3D lb = origin - u * pw - v * ph;
                const QVector3D rb = origin + u * pw - v * ph;
                const QVector3D rt = origin + u * pw + v * ph;
                const QVector3D lt = origin - u * pw + v * ph;
                addLine(lb, rb, kJointGoldLine); addLine(rb, rt, kJointGoldLine);
                addLine(rt, lt, kJointGoldLine); addLine(lt, lb, kJointGoldLine);

                for (int i = -2; i <= 2; ++i)
                {
                    if (i == 0) continue;
                    const float ratio = static_cast<float>(i) / 3.0f;
                    addLine(origin + u * (pw * ratio) - v * ph, origin + u * (pw * ratio) + v * ph, kJointGoldLine);
                }
                for (int i = -1; i <= 1; ++i)
                {
                    if (i == 0) continue;
                    const float ratio = static_cast<float>(i) / 2.0f;
                    addLine(origin - u * pw + v * (ph * ratio), origin + u * pw + v * (ph * ratio), kJointGoldLine);
                }
                const QVector3D ptCtr = origin + nAxis * (s * 0.015f);
                addCircleNormal(ptCtr, nAxis, ptR, kJointGoldLine, 20);
                addLine(ptCtr - u * ptR, ptCtr + u * ptR, kJointGoldLine);
                addLine(ptCtr - v * ptR, ptCtr + v * ptR, kJointGoldLine);

                const QVector3D arrowTip = origin + nAxis * nLen;
                addLine(ptCtr + nAxis * ptR, arrowTip, kJointGoldLine);
                addLine(arrowTip, arrowTip - nAxis * aLen + u * aWid, kJointGoldLine);
                addLine(arrowTip, arrowTip - nAxis * aLen - u * aWid, kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::PointLine:
            {
                // 1:1 原版 buildPointOnLineSymbol
                const float lineHalfL = s * 1.15f;
                const float endTick   = s * 0.24f;
                const float ptR       = s * 0.16f;
                const float arrHalfL  = s * 0.62f;
                const float aLen      = s * 0.15f;
                const float aWid      = s * 0.08f;

                const QVector3D lStart = origin - nAxis * lineHalfL;
                const QVector3D lEnd   = origin + nAxis * lineHalfL;
                addLine(lStart, lEnd, kJointGoldLine);
                addLine(lStart - u * (endTick * 0.5f), lStart + u * (endTick * 0.5f), kJointGoldLine);
                addLine(lEnd   - u * (endTick * 0.5f), lEnd   + u * (endTick * 0.5f), kJointGoldLine);

                addCircleNormal(origin, nAxis, ptR, kJointGoldLine, 20);
                addLine(origin - u * ptR, origin + u * ptR, kJointGoldLine);
                addLine(origin - v * ptR, origin + v * ptR, kJointGoldLine);
                const float dR = ptR * 0.55f;
                addLine(origin + u * dR, origin + v * dR, kJointGoldLine);
                addLine(origin + v * dR, origin - u * dR, kJointGoldLine);
                addLine(origin - u * dR, origin - v * dR, kJointGoldLine);
                addLine(origin - v * dR, origin + u * dR, kJointGoldLine);

                const QVector3D aStart = origin - nAxis * arrHalfL;
                const QVector3D aEnd   = origin + nAxis * arrHalfL;
                addLine(aStart, aEnd, kJointGoldLine);
                addLine(aEnd,   aEnd   - nAxis * aLen + u * aWid, kJointGoldLine);
                addLine(aEnd,   aEnd   - nAxis * aLen - u * aWid, kJointGoldLine);
                addLine(aStart, aStart + nAxis * aLen + u * aWid, kJointGoldLine);
                addLine(aStart, aStart + nAxis * aLen - u * aWid, kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::PointOnCurve:
            {
                // 1:1 原版 buildPointOnCurveSymbol
                const float arcRadius    = s * 1.6f;
                const float arcHalfAngle = 0.62f;
                const int arcSegments    = 28;
                const float ptR          = s * 0.16f;
                const float arrHalfL     = s * 0.5f;
                const float aLen         = s * 0.15f;
                const float aWid         = s * 0.08f;

                const QVector3D arcCenter = origin - u * arcRadius;
                auto arcPoint = [&](float angle) -> QVector3D {
                    return arcCenter + u * (arcRadius * std::cos(angle)) + nAxis * (arcRadius * std::sin(angle));
                };
                QVector3D prev = arcPoint(-arcHalfAngle);
                for (int i = 1; i <= arcSegments; ++i)
                {
                    const float ang = -arcHalfAngle + (2.0f * arcHalfAngle * static_cast<float>(i) / static_cast<float>(arcSegments));
                    const QVector3D cur = arcPoint(ang);
                    addLine(prev, cur, kJointGoldLine);
                    prev = cur;
                }
                const float endTick = s * 0.14f;
                const QVector3D sPt = arcPoint(-arcHalfAngle);
                const QVector3D ePt = arcPoint(arcHalfAngle);
                addLine(sPt - u * (endTick * 0.5f), sPt + u * (endTick * 0.5f), kJointGoldLine);
                addLine(ePt - u * (endTick * 0.5f), ePt + u * (endTick * 0.5f), kJointGoldLine);

                addCircleNormal(origin, u, ptR, kJointGoldLine, 20);
                addLine(origin - v * ptR, origin + v * ptR, kJointGoldLine);
                addLine(origin - nAxis * ptR, origin + nAxis * ptR, kJointGoldLine);
                const float dR = ptR * 0.55f;
                addLine(origin + nAxis * dR, origin + v * dR, kJointGoldLine);
                addLine(origin + v * dR, origin - nAxis * dR, kJointGoldLine);
                addLine(origin - nAxis * dR, origin - v * dR, kJointGoldLine);
                addLine(origin - v * dR, origin + nAxis * dR, kJointGoldLine);

                const QVector3D aStart = origin - nAxis * arrHalfL;
                const QVector3D aEnd   = origin + nAxis * arrHalfL;
                addLine(aStart, aEnd, kJointGoldLine);
                addLine(aEnd,   aEnd   - nAxis * aLen + v * aWid, kJointGoldLine);
                addLine(aEnd,   aEnd   - nAxis * aLen - v * aWid, kJointGoldLine);
                addLine(aStart, aStart + nAxis * aLen + v * aWid, kJointGoldLine);
                addLine(aStart, aStart + nAxis * aLen - v * aWid, kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::CurveOnCurve:
            {
                // 1:1 原版 buildCurveOnCurveSymbol
                const float curveHalfLen = s * 0.9f;
                const float curveWarp    = s * 0.35f;
                const int curveSegments  = 20;
                auto curvePoint = [&](float sp, float sign) -> QVector3D {
                    const float ratio = sp / curveHalfLen;
                    const float h = sign * curveWarp * (1.0f - ratio * ratio);
                    return origin + nAxis * sp + v * h;
                };
                for (float sign : {-1.0f, 1.0f})
                {
                    QVector3D prev = curvePoint(-curveHalfLen, sign);
                    for (int i = 1; i <= curveSegments; ++i)
                    {
                        const float sp = -curveHalfLen + (2.0f * curveHalfLen * static_cast<float>(i) / static_cast<float>(curveSegments));
                        const QVector3D cur = curvePoint(sp, sign);
                        addLine(prev, cur, kJointGoldLine);
                        prev = cur;
                    }
                    const float endTick = s * 0.12f;
                    const QVector3D cS = curvePoint(-curveHalfLen, sign);
                    const QVector3D cE = curvePoint(curveHalfLen, sign);
                    addLine(cS - u * (endTick * 0.5f), cS + u * (endTick * 0.5f), kJointGoldLine);
                    addLine(cE - u * (endTick * 0.5f), cE + u * (endTick * 0.5f), kJointGoldLine);
                }
                const float ptR = s * 0.14f;
                addCircleNormal(origin, v, ptR, kJointGoldLine, 20);
                addLine(origin - u * ptR, origin + u * ptR, kJointGoldLine);
                addLine(origin - nAxis * ptR, origin + nAxis * ptR, kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::PointOnSurface:
            {
                // 1:1 原版 buildPointOnSurfaceSymbol：5×5 枕形凹陷三角化曲面片 + 波谷中心圆十字
                const float halfW = s * 0.95f;
                const float halfH = s * 0.62f;
                const float ptR   = s * 0.11f;
                const float warp  = s * 0.42f;
                QVector3D grid[5][5];
                for (int i = 0; i < 5; ++i)
                {
                    for (int k = 0; k < 5; ++k)
                    {
                        const float su = -halfW + (2.0f * halfW * static_cast<float>(i) / 4.0f);
                        const float sv = -halfH + (2.0f * halfH * static_cast<float>(k) / 4.0f);
                        const float sn = 2.0f * static_cast<float>(i) / 4.0f - 1.0f;
                        const float tn = 2.0f * static_cast<float>(k) / 4.0f - 1.0f;
                        const float h = -warp * (1.0f - sn * sn) * (1.0f - tn * tn);
                        grid[i][k] = origin + u * su + v * sv + nAxis * h;
                    }
                }
                for (int i = 0; i < 5; ++i)
                {
                    for (int k = 0; k < 5; ++k)
                    {
                        if (i + 1 < 5) addLine(grid[i][k], grid[i + 1][k], kJointGoldLine);
                        if (k + 1 < 5) addLine(grid[i][k], grid[i][k + 1], kJointGoldLine);
                    }
                }
                for (int i = 0; i < 4; ++i)
                {
                    for (int k = 0; k < 4; ++k)
                    {
                        if ((i + k) % 2 == 0) addLine(grid[i][k], grid[i + 1][k + 1], kJointGoldLine);
                        else                  addLine(grid[i + 1][k], grid[i][k + 1], kJointGoldLine);
                    }
                }
                const QVector3D ptCtr = grid[2][2] + nAxis * (s * 0.015f);
                addCircleNormal(ptCtr, nAxis, ptR, kJointGoldLine, 20);
                addLine(ptCtr - u * ptR, ptCtr + u * ptR, kJointGoldLine);
                addLine(ptCtr - v * ptR, ptCtr + v * ptR, kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::Universal:
            {
                // 1:1 原版 buildUniversalSymbol：双 U 形厚叉架 + 中央正交双十字销圆柱 + 自旋延伸轴
                auto safeNorm = [](const QVector3D& val, const QVector3D& fb) -> QVector3D {
                    return (val.lengthSquared() <= 1.0e-12f) ? fb : val.normalized();
                };
                auto makePerp = [](const QVector3D& ax) -> QVector3D {
                    const QVector3D h = (std::abs(ax.x()) < 0.8f) ? QVector3D(1, 0, 0)
                                      : ((std::abs(ax.y()) < 0.8f) ? QVector3D(0, 1, 0) : QVector3D(0, 0, 1));
                    const QVector3D r = QVector3D::crossProduct(ax, h);
                    return (r.lengthSquared() <= 1.0e-12f) ? QVector3D(1, 0, 0) : r.normalized();
                };
                auto orthoPin = [&](const QVector3D& pin, const QVector3D& spin) -> QVector3D {
                    const QVector3D r = pin - spin * QVector3D::dotProduct(pin, spin);
                    return (r.lengthSquared() <= 1.0e-12f) ? makePerp(spin) : r.normalized();
                };

                const QVector3D sA = safeNorm(j.axisWorld, QVector3D(1, 0, 0));
                const QVector3D sB = safeNorm(j.tertiaryAxisWorld, QVector3D(0, 1, 0));
                const QVector3D cA = orthoPin(j.secondaryAxisWorld, sA);
                const QVector3D cB = orthoPin(j.quaternaryAxisWorld, sB);

                const float pinHalfL = s * 0.36f;
                const float pinR     = s * 0.075f;
                const float yokeInR  = s * 0.54f;
                const float yokeOutR = s * 0.64f;
                const float spinLen  = s * 1.20f;

                auto addCenteredCyl = [&](const QVector3D& ax) {
                    const QVector3D st = origin - ax * pinHalfL;
                    const QVector3D en = origin + ax * pinHalfL;
                    const QVector3D cu = makePerp(ax);
                    const QVector3D cv = QVector3D::crossProduct(ax, cu).normalized();
                    addCircleUV(st, cu, cv, pinR, kJointBrownLine, 12);
                    addCircleUV(en, cu, cv, pinR, kJointBrownLine, 12);
                    addLine(st + cu * pinR, en + cu * pinR, kJointBrownLine);
                    addLine(st - cu * pinR, en - cu * pinR, kJointBrownLine);
                    addLine(st + cv * pinR, en + cv * pinR, kJointBrownLine);
                    addLine(st - cv * pinR, en - cv * pinR, kJointBrownLine);
                };
                auto addSemiArc = [&](const QVector3D& spinAx, const QVector3D& crossAx, float rad) {
                    QVector3D prev = origin + crossAx * rad;
                    for (int i = 1; i <= 24; ++i)
                    {
                        const float ang = kPiF * static_cast<float>(i) / 24.0f;
                        const QVector3D cur = origin + crossAx * (std::cos(ang) * rad) + spinAx * (std::sin(ang) * rad);
                        addLine(prev, cur, kJointBrownLine);
                        prev = cur;
                    }
                };
                auto addYoke = [&](const QVector3D& spinAx, const QVector3D& crossAx) {
                    addSemiArc(spinAx, crossAx, yokeInR);
                    addSemiArc(spinAx, crossAx, yokeOutR);
                    addLine(origin + crossAx * yokeInR, origin + crossAx * yokeOutR, kJointBrownLine);
                    addLine(origin - crossAx * yokeInR, origin - crossAx * yokeOutR, kJointBrownLine);
                    addLine(origin + crossAx * pinHalfL, origin + crossAx * yokeInR, kJointBrownLine);
                    addLine(origin - crossAx * pinHalfL, origin - crossAx * yokeInR, kJointBrownLine);
                    addLine(origin + spinAx * yokeOutR, origin + spinAx * spinLen, kJointBrownLine);
                };

                addCenteredCyl(cA);
                addCenteredCyl(cB);
                addYoke(sA, cA);
                addYoke(sB, cB);
                break;
            }
            case JointGlyph3D::Kind::Planar:
            {
                // 1:1 原版 buildPlanarSymbol
                const float pw = s * 1.05f;
                const float ph = s * 0.72f;
                const float aHalfU = s * 0.66f;
                const float aHalfV = s * 0.43f;
                const float aLen = s * 0.13f;
                const float aWid = s * 0.07f;
                const float rotR = s * 0.46f;
                const float nLen = s * 0.55f;

                const QVector3D lb = origin - u * pw - v * ph;
                const QVector3D rb = origin + u * pw - v * ph;
                const QVector3D rt = origin + u * pw + v * ph;
                const QVector3D lt = origin - u * pw + v * ph;
                addLine(lb, rb, kJointGoldLine); addLine(rb, rt, kJointGoldLine);
                addLine(rt, lt, kJointGoldLine); addLine(lt, lb, kJointGoldLine);

                addLine(origin - u * pw - v * (ph * 0.33f), origin + u * pw - v * (ph * 0.33f), kJointGoldLine);
                addLine(origin - u * pw + v * (ph * 0.33f), origin + u * pw + v * (ph * 0.33f), kJointGoldLine);
                addLine(origin - u * (pw * 0.45f) - v * ph, origin - u * (pw * 0.45f) + v * ph, kJointGoldLine);
                addLine(origin + u * (pw * 0.45f) - v * ph, origin + u * (pw * 0.45f) + v * ph, kJointGoldLine);

                const QVector3D arrO = origin + nAxis * (s * 0.025f);
                auto addDblArrow = [&](const QVector3D& dir, const QVector3D& side, float hL) {
                    const QVector3D st = arrO - dir * hL;
                    const QVector3D en = arrO + dir * hL;
                    addLine(st, en, kJointGoldLine);
                    addLine(en, en - dir * aLen + side * aWid, kJointGoldLine);
                    addLine(en, en - dir * aLen - side * aWid, kJointGoldLine);
                    addLine(st, st + dir * aLen + side * aWid, kJointGoldLine);
                    addLine(st, st + dir * aLen - side * aWid, kJointGoldLine);
                };
                addDblArrow(u, v, aHalfU);
                addDblArrow(v, u, aHalfV);

                const QVector3D nTip = origin + nAxis * nLen;
                addLine(origin, nTip, kJointGoldLine);
                addLine(nTip - u * (s * 0.10f), nTip + u * (s * 0.10f), kJointGoldLine);

                const float startA = kPiF * 0.15f;
                const float endA   = kPiF * 1.72f;
                QVector3D prev = arrO + u * (std::cos(startA) * rotR) + v * (std::sin(startA) * rotR);
                for (int i = 1; i <= 24; ++i)
                {
                    const float ang = startA + (endA - startA) * (static_cast<float>(i) / 24.0f);
                    const QVector3D cur = arrO + u * (std::cos(ang) * rotR) + v * (std::sin(ang) * rotR);
                    addLine(prev, cur, kJointGoldLine);
                    prev = cur;
                }
                const QVector3D tang = (-u * std::sin(endA) + v * std::cos(endA)).normalized();
                const QVector3D rad  = (u * std::cos(endA) + v * std::sin(endA)).normalized();
                addLine(prev, prev - tang * aLen + rad * aWid, kJointGoldLine);
                addLine(prev, prev - tang * aLen - rad * aWid, kJointGoldLine);

                const float cm = s * 0.075f;
                addLine(origin - u * cm, origin + u * cm, kJointGoldLine);
                addLine(origin - v * cm, origin + v * cm, kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::Parallel:
            {
                // 1:1 原版 buildParallelSymbol
                const float halfL  = s * 0.95f;
                const float spc    = s * 0.23f;
                const float aLen   = s * 0.16f;
                const float aWid   = s * 0.08f;
                const float endCap = s * 0.09f;

                for (float sgn : {1.0f, -1.0f})
                {
                    const QVector3D ctr = origin + u * (spc * sgn);
                    const QVector3D st  = ctr - nAxis * halfL;
                    const QVector3D en  = ctr + nAxis * halfL;
                    addLine(st, en, kJointGoldLine);
                    addLine(en, en - nAxis * aLen + u * aWid, kJointGoldLine);
                    addLine(en, en - nAxis * aLen - u * aWid, kJointGoldLine);
                    addLine(st - u * endCap, st + u * endCap, kJointGoldLine);
                }
                addLine(origin - v * (s * 0.08f), origin + v * (s * 0.08f), kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::Direction:
            {
                // 1:1 原版 buildDirectionSymbol：双对齐三维姿态锁定坐标架
                const float halfGap = s * 0.20f;
                const float actArm  = s * 0.38f;
                const float basArm  = s * 0.28f;
                const float aLen    = s * 0.13f;
                const float aWid    = s * 0.08f;

                const QVector3D basCtr = origin - nAxis * halfGap;
                const QVector3D actCtr = origin + nAxis * halfGap;
                addLine(basCtr, basCtr + nAxis * basArm, kJointGoldLine);
                addLine(basCtr, basCtr + u * basArm, kJointGoldLine);
                addLine(basCtr, basCtr + v * basArm, kJointGoldLine);

                const QVector3D nTip = actCtr + nAxis * actArm;
                const QVector3D uTip = actCtr + u * actArm;
                const QVector3D vTip = actCtr + v * actArm;
                addLine(actCtr, nTip, kJointGoldLine);
                addLine(actCtr, uTip, kJointGoldLine);
                addLine(actCtr, vTip, kJointGoldLine);
                addLine(nTip, nTip - nAxis * aLen + u * aWid, kJointGoldLine);
                addLine(nTip, nTip - nAxis * aLen - u * aWid, kJointGoldLine);
                addLine(uTip, uTip - u * aLen + v * aWid, kJointGoldLine);
                addLine(uTip, uTip - u * aLen - v * aWid, kJointGoldLine);
                addLine(vTip, vTip - v * aLen + nAxis * aWid, kJointGoldLine);
                addLine(vTip, vTip - v * aLen - nAxis * aWid, kJointGoldLine);

                addLine(basCtr, actCtr, kJointGoldLine);
                addLine(basCtr + nAxis * basArm, nTip, kJointGoldLine);
                addLine(basCtr + u * basArm, uTip, kJointGoldLine);
                addLine(basCtr + v * basArm, vTip, kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::Perpendicular:
            {
                // 1:1 原版 buildPerpendicularSymbol
                const QVector3D actAx = nAxis;
                QVector3D basAx = j.secondaryAxisWorld;
                if (basAx.lengthSquared() < kEps)
                    basAx = u;
                else
                    basAx.normalize();
                if (QVector3D::crossProduct(actAx, basAx).lengthSquared() < 1.0e-6f)
                    basAx = u;

                const float halfL  = s * 0.95f;
                const float raSize = s * 0.26f;
                const float aLen   = s * 0.16f;
                const float aWid   = s * 0.08f;
                const float endCap = s * 0.09f;

                const QVector3D aSt = origin - actAx * halfL;
                const QVector3D aEn = origin + actAx * halfL;
                const QVector3D bSt = origin - basAx * halfL;
                const QVector3D bEn = origin + basAx * halfL;
                addLine(aSt, aEn, kJointGoldLine);
                addLine(bSt, bEn, kJointGoldLine);

                addLine(aEn, aEn - actAx * aLen + basAx * aWid, kJointGoldLine);
                addLine(aEn, aEn - actAx * aLen - basAx * aWid, kJointGoldLine);
                addLine(bEn, bEn - basAx * aLen + actAx * aWid, kJointGoldLine);
                addLine(bEn, bEn - basAx * aLen - actAx * aWid, kJointGoldLine);

                addLine(aSt - basAx * endCap, aSt + basAx * endCap, kJointGoldLine);
                addLine(bSt - actAx * endCap, bSt + actAx * endCap, kJointGoldLine);

                const QVector3D corner = origin + actAx * raSize + basAx * raSize;
                addLine(origin + actAx * raSize, corner, kJointGoldLine);
                addLine(corner, origin + basAx * raSize, kJointGoldLine);

                const float ms = s * 0.07f;
                addLine(origin + actAx * ms, origin + basAx * ms, kJointGoldLine);
                addLine(origin + basAx * ms, origin - actAx * ms, kJointGoldLine);
                addLine(origin - actAx * ms, origin - basAx * ms, kJointGoldLine);
                addLine(origin - basAx * ms, origin + actAx * ms, kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::ConstantVelocity:
            {
                // 1:1 原版 buildConstantVelocitySymbol：双环中心球笼 + 两端等速旋转环 + 夹角平分 "=" 号
                const QVector3D nA = nAxis;
                QVector3D nB = (j.secondaryAxisWorld.lengthSquared() < kEps) ? QVector3D(0, 1, 0) : j.secondaryAxisWorld.normalized();

                const float cageR   = s * 0.19f;
                const float ringR   = s * 0.17f;
                const float shaftL  = s * 0.72f;
                const float ringOff = s * 0.47f;

                addCircleNormal(origin, nA, cageR, kJointGoldLine, 20);
                addCircleNormal(origin, nB, cageR, kJointGoldLine, 20);
                addLine(origin + nA * cageR, origin + nA * shaftL, kJointGoldLine);
                addLine(origin + nB * cageR, origin + nB * shaftL, kJointGoldLine);

                auto addRotRing = [&](const QVector3D& ctr, const QVector3D& ax) {
                    QVector3D ru, rv;
                    buildRightHandBasis(ax, ru, rv);
                    addCircleUV(ctr, ru, rv, ringR, kJointGoldLine, 20);
                    const float ang = kPiF * 0.25f;
                    const QVector3D tip = ctr + ru * (ringR * std::cos(ang)) + rv * (ringR * std::sin(ang));
                    const QVector3D tang = (-ru * std::sin(ang) + rv * std::cos(ang)).normalized();
                    addLine(tip, tip - tang * (s * 0.11f) + ax * (s * 0.065f), kJointGoldLine);
                    addLine(tip, tip - tang * (s * 0.11f) - ax * (s * 0.065f), kJointGoldLine);
                };
                addRotRing(origin + nA * ringOff, nA);
                addRotRing(origin + nB * ringOff, nB);

                QVector3D bis = nA + nB;
                bis = (bis.lengthSquared() < kEps) ? nA : bis.normalized();
                QVector3D plN = QVector3D::crossProduct(nA, nB);
                if (plN.lengthSquared() < kEps)
                {
                    QVector3D tmp;
                    buildRightHandBasis(bis, plN, tmp);
                }
                else
                {
                    plN.normalize();
                }
                QVector3D eqOff = QVector3D::crossProduct(plN, bis);
                eqOff = (eqOff.lengthSquared() < kEps) ? nA : eqOff.normalized();
                const QVector3D eqCtr = origin + bis * (s * 0.42f);
                const float eqHalfL = s * 0.11f;
                const float eqGap   = s * 0.065f;
                addLine(eqCtr - eqOff * eqGap - plN * eqHalfL, eqCtr - eqOff * eqGap + plN * eqHalfL, kJointGoldLine);
                addLine(eqCtr + eqOff * eqGap - plN * eqHalfL, eqCtr + eqOff * eqGap + plN * eqHalfL, kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::Gear:
            {
                // 1:1 原版 buildGearCouplingSymbol（真实啮合点锚定 + 正传动比外啮合双外齿轮 / 负传动比内啮合内齿圈+小轮）
                const QVector3D jO1 = origin;
                const QVector3D jO2 = j.secondOriginWorld;
                const QVector3D ax1 = nAxis;
                QVector3D ax2 = (j.secondaryAxisWorld.lengthSquared() < kEps) ? ax1 : j.secondaryAxisWorld.normalized();
                if (QVector3D::dotProduct(ax1, ax2) < 0.0f) ax2 = -ax2;

                QVector3D plN = ax1 + ax2;
                plN = (plN.lengthSquared() < kEps) ? ax1 : plN.normalized();

                QVector3D radDir = jO2 - jO1;
                radDir -= plN * QVector3D::dotProduct(radDir, plN);
                if (radDir.lengthSquared() < 1.0e-6f)
                {
                    QVector3D tmp;
                    buildRightHandBasis(plN, radDir, tmp);
                }
                else
                {
                    radDir.normalize();
                }
                const QVector3D tanDir = QVector3D::crossProduct(plN, radDir).normalized();
                const QVector3D symOrig = (jO1 + jO2) * 0.5f;
                const double ratio = (std::abs(j.paramValue) < 1.0e-6) ? 1.0 : j.paramValue;
                const bool internalMesh = (ratio < 0.0);

                QVector3D realContact = symOrig;
                {
                    QVector3D linkV = jO2 - jO1;
                    linkV -= plN * QVector3D::dotProduct(linkV, plN);
                    const float d = linkV.length();
                    if (d > 1.0e-4f)
                    {
                        const float t = static_cast<float>(std::abs(ratio));
                        float r2 = 0.0f;
                        if (!internalMesh)
                        {
                            r2 = d / (1.0f + t);
                        }
                        else if (std::abs(t - 1.0f) > 1.0e-3f)
                        {
                            r2 = d - (t * d) / (t - 1.0f);
                            r2 = std::clamp(r2, -2.0f * d, 2.0f * d);
                        }
                        realContact = jO2 - radDir * r2;
                    }
                }

                const float maxR = s * 0.55f;
                const float minR = s * 0.24f;

                auto drawSpurGear = [&](const QVector3D& ctr, float pitchR, int teeth) {
                    const float rootR  = pitchR * 0.83f;
                    const float outerR = pitchR * 1.13f;
                    const float hubR   = pitchR * 0.28f;
                    const int vCnt = teeth * 4;
                    QVector3D prev;
                    for (int i = 0; i <= vCnt; ++i)
                    {
                        const int w = i % vCnt;
                        const float ang = 2.0f * kPiF * static_cast<float>(w) / static_cast<float>(vCnt);
                        const int ph = w % 4;
                        const float r = (ph == 1 || ph == 2) ? outerR : rootR;
                        const QVector3D cur = ctr + radDir * (std::cos(ang) * r) + tanDir * (std::sin(ang) * r);
                        if (i > 0) addLine(prev, cur, kJointGoldLine);
                        prev = cur;
                    }
                    addCircleUV(ctr, radDir, tanDir, pitchR, kJointGoldLine, 28);
                    addCircleUV(ctr, radDir, tanDir, hubR, kJointGoldLine, 18);
                    for (int i = 0; i < 4; ++i)
                    {
                        const float ang = 0.5f * kPiF * static_cast<float>(i);
                        const QVector3D spk = radDir * std::cos(ang) + tanDir * std::sin(ang);
                        addLine(ctr + spk * hubR, ctr + spk * rootR, kJointGoldLine);
                    }
                    addLine(ctr - plN * (s * 0.15f), ctr + plN * (s * 0.15f), kJointGoldLine);
                };

                if (!internalMesh)
                {
                    const float visRatio = std::clamp(static_cast<float>(std::abs(ratio)), 0.35f, 2.85f);
                    float r2 = std::max(minR, maxR / std::max(1.0f, visRatio));
                    float r1 = std::max(minR, r2 * visRatio);
                    const float ctrDist = r1 + r2 + s * 0.04f;
                    QVector3D c1 = symOrig - radDir * (ctrDist * 0.5f);
                    QVector3D c2 = symOrig + radDir * (ctrDist * 0.5f);
                    const QVector3D delta = realContact - (c1 + radDir * r1);
                    c1 += delta;
                    c2 += delta;
                    drawSpurGear(c1, r1, 12);
                    drawSpurGear(c2, r2, 10);
                    const QVector3D cp = c1 + radDir * r1;
                    addLine(cp - tanDir * (s * 0.08f), cp + tanDir * (s * 0.08f), kJointGoldLine);
                }
                else
                {
                    float visRatioI = static_cast<float>(std::abs(ratio));
                    visRatioI = std::min(2.85f, std::max(visRatioI, 1.0f / std::max(visRatioI, 0.01f)));
                    const float ringPitch = maxR * 0.82f;
                    const float pinionR = std::max(minR * 0.5f, ringPitch / visRatioI);
                    const QVector3D ringCtr = realContact - radDir * ringPitch;
                    const QVector3D pinCtr  = ringCtr + radDir * (ringPitch - pinionR);

                    const float rimOuter = ringPitch * 1.24f;
                    const float rootR    = ringPitch * 1.17f;
                    const float tipR     = ringPitch * 0.87f;
                    addCircleUV(ringCtr, radDir, tanDir, rimOuter, kJointGoldLine, 36);
                    const int vCnt = 16 * 4;
                    QVector3D prev;
                    for (int i = 0; i <= vCnt; ++i)
                    {
                        const int w = i % vCnt;
                        const float ang = 2.0f * kPiF * static_cast<float>(w) / static_cast<float>(vCnt);
                        const int ph = w % 4;
                        const float r = (ph == 1 || ph == 2) ? tipR : rootR;
                        const QVector3D cur = ringCtr + radDir * (std::cos(ang) * r) + tanDir * (std::sin(ang) * r);
                        if (i > 0) addLine(prev, cur, kJointGoldLine);
                        prev = cur;
                    }
                    addLine(ringCtr - plN * (s * 0.15f), ringCtr + plN * (s * 0.15f), kJointGoldLine);
                    drawSpurGear(pinCtr, pinionR, 10);
                    addLine(realContact - tanDir * (s * 0.08f), realContact + tanDir * (s * 0.08f), kJointGoldLine);
                }
                break;
            }
            case JointGlyph3D::Kind::GearRack:
            {
                // 1:1 原版 buildRackPinionCouplingSymbol：12 齿外齿轮 + 8 齿直齿条 + 运动方向箭头
                QVector3D rackDir = j.secondaryAxisWorld - nAxis * QVector3D::dotProduct(j.secondaryAxisWorld, nAxis);
                if (rackDir.lengthSquared() < 1.0e-6f) rackDir = u;
                else rackDir.normalize();

                QVector3D contactN = QVector3D::crossProduct(nAxis, rackDir);
                if (contactN.lengthSquared() < 1.0e-6f) contactN = v;
                else contactN.normalize();
                if (QVector3D::dotProduct(j.secondOriginWorld - origin, contactN) < 0.0f)
                    contactN = -contactN;

                const float pitchR = s * 0.50f;
                const float rootR  = pitchR * 0.83f;
                const float outerR = pitchR * 1.13f;
                const float hubR   = pitchR * 0.28f;
                const float rackHalfL  = s * 1.05f;
                const float toothH     = s * 0.14f;
                const float rackBodyH  = s * 0.24f;
                const float rackTipOff = outerR * 0.97f;
                const float rackRootOff = rackTipOff + toothH;
                const float rackBackOff = rackRootOff + rackBodyH;

                const int gVerts = 12 * 4;
                QVector3D prevG;
                for (int i = 0; i <= gVerts; ++i)
                {
                    const int w = i % gVerts;
                    const float ang = 2.0f * kPiF * static_cast<float>(w) / static_cast<float>(gVerts);
                    const int ph = w % 4;
                    const float r = (ph == 1 || ph == 2) ? outerR : rootR;
                    const QVector3D cur = origin + rackDir * (std::cos(ang) * r) + contactN * (std::sin(ang) * r);
                    if (i > 0) addLine(prevG, cur, kJointGoldLine);
                    prevG = cur;
                }
                addCircleUV(origin, rackDir, contactN, pitchR, kJointGoldLine, 28);
                addCircleUV(origin, rackDir, contactN, hubR, kJointGoldLine, 18);
                for (int i = 0; i < 4; ++i)
                {
                    const float ang = 0.5f * kPiF * static_cast<float>(i);
                    const QVector3D spk = rackDir * std::cos(ang) + contactN * std::sin(ang);
                    addLine(origin + spk * hubR, origin + spk * rootR, kJointGoldLine);
                }
                addLine(origin - nAxis * (s * 0.18f), origin + nAxis * (s * 0.18f), kJointGoldLine);

                const int rackTeeth = 8;
                const float toothPitch = (rackHalfL * 2.0f) / static_cast<float>(rackTeeth);
                QVector3D prevR;
                for (int i = 0; i <= rackTeeth * 2; ++i)
                {
                    const float along = -rackHalfL + toothPitch * 0.5f * static_cast<float>(i);
                    const float off   = (i % 2 == 0) ? rackRootOff : rackTipOff;
                    const QVector3D cur = origin + rackDir * along + contactN * off;
                    if (i > 0) addLine(prevR, cur, kJointGoldLine);
                    prevR = cur;
                }
                const QVector3D rLR = origin - rackDir * rackHalfL + contactN * rackRootOff;
                const QVector3D rRR = origin + rackDir * rackHalfL + contactN * rackRootOff;
                const QVector3D rLB = origin - rackDir * rackHalfL + contactN * rackBackOff;
                const QVector3D rRB = origin + rackDir * rackHalfL + contactN * rackBackOff;
                addLine(rLR, rLB, kJointGoldLine);
                addLine(rLB, rRB, kJointGoldLine);
                addLine(rRB, rRR, kJointGoldLine);

                const QVector3D motDir = (j.paramValue < 0.0) ? -rackDir : rackDir;
                const QVector3D arrCtr = origin + contactN * (rackBackOff + s * 0.13f);
                const QVector3D arrSt  = arrCtr - motDir * (s * 0.48f);
                const QVector3D arrEn  = arrCtr + motDir * (s * 0.48f);
                addLine(arrSt, arrEn, kJointGoldLine);
                addLine(arrEn, arrEn - motDir * (s * 0.14f) + contactN * (s * 0.07f), kJointGoldLine);
                addLine(arrEn, arrEn - motDir * (s * 0.14f) - contactN * (s * 0.07f), kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::CableCoupling:
            {
                addCircleUV(origin, u, v, s * 0.36f, kJointGoldLine, 24);
                addCircleNormal(j.secondOriginWorld, j.secondaryAxisWorld, s * 0.36f, kJointGoldLine, 24);
                addLine(origin, j.secondOriginWorld, kJointGoldLine);
                break;
            }
            case JointGlyph3D::Kind::DriveRotary:
            {
                // 1:1 原版 createOrUpdateDriveSymbol(isRotation=true)，蓝 (0, 120, 255)
                const QVector3D axisEnd = origin + nAxis * (s * 1.45f);
                addLine(origin - nAxis * (s * 0.25f), axisEnd, kDriveBlueLine);
                appendOrigConeHead(axisEnd + nAxis * (s * 0.30f), nAxis, u, v,
                                   s * 0.30f, s * 0.115f, kDriveBlueLine, kDriveBlueFace);
                appendOrigRightHandArcArrow(origin + nAxis * (s * 1.02f), nAxis, u, v,
                                            s * 0.72f, s * 0.28f, s * 0.105f, kDriveBlueLine, kDriveBlueFace, 32);
                break;
            }
            case JointGlyph3D::Kind::DriveLinear:
            {
                // 1:1 原版 createOrUpdateDriveSymbol(isRotation=false)，蓝 (0, 120, 255)
                const float tickR = s * 0.22f;
                addLine(origin - u * tickR, origin + u * tickR, kDriveBlueLine);
                addLine(origin - v * tickR, origin + v * tickR, kDriveBlueLine);
                const QVector3D shaftEnd = origin + nAxis * (s * 1.55f);
                addLine(origin - nAxis * (s * 0.30f), shaftEnd, kDriveBlueLine);
                appendOrigConeHead(shaftEnd + nAxis * (s * 0.34f), nAxis, u, v,
                                   s * 0.34f, s * 0.13f, kDriveBlueLine, kDriveBlueFace);
                break;
            }
            case JointGlyph3D::Kind::TranslationalSpring:
            {
                // 1:1 原版 buildTranslationalSpringSymbolImpl：6 半波锯齿弹簧 + 可选同轴 C-T 型阻尼缸筒活塞，蓝 (0, 128, 255)
                const float L         = s * 1.5f;
                const float zigWidth  = s * 0.6f;
                const float springAmp = s * 0.25f;
                const int numZigZags  = 6;
                const float step      = (2.0f * zigWidth) / static_cast<float>(numZigZags);

                std::vector<QVector3D> spPts;
                spPts.push_back(origin - nAxis * L);
                spPts.push_back(origin - nAxis * zigWidth);
                for (int i = 1; i < numZigZags; ++i)
                {
                    const float x = -zigWidth + static_cast<float>(i) * step;
                    const float y = (i % 2 == 1) ? -springAmp : springAmp;
                    spPts.push_back(origin + nAxis * x + u * y);
                }
                spPts.push_back(origin + nAxis * zigWidth);
                spPts.push_back(origin + nAxis * L);
                for (std::size_t i = 0; i + 1 < spPts.size(); ++i)
                    addLine(spPts[i], spPts[i + 1], kSpringBlueLine);

                if (j.dampingEnabled)
                {
                    const float cBaseX  = -s * 0.4f;
                    const float cOpenX  =  s * 0.4f;
                    const float cylW    =  s * 0.4f;
                    const float pistonW =  s * 0.25f;
                    addLine(origin - nAxis * L, origin + nAxis * cBaseX, kSpringBlueLine);
                    addLine(origin + nAxis * cBaseX + u * cylW, origin + nAxis * cBaseX - u * cylW, kSpringBlueLine);
                    addLine(origin + nAxis * cBaseX + u * cylW, origin + nAxis * cOpenX + u * cylW, kSpringBlueLine);
                    addLine(origin + nAxis * cBaseX - u * cylW, origin + nAxis * cOpenX - u * cylW, kSpringBlueLine);
                    addLine(origin + nAxis * L, origin, kSpringBlueLine);
                    addLine(origin + u * pistonW, origin - u * pistonW, kSpringBlueLine);
                }
                break;
            }
            case JointGlyph3D::Kind::TorsionSpring:
            {
                // 1:1 原版 buildTorsionalSpringSymbolImpl：u-v 平面并联回路（中线 + 右侧 +u 锯齿弹簧分支 + 可选左侧 -u C-T 阻尼分支），橙 (255, 128, 0)
                const float H = s * 0.8f;
                const float W = s * 1.0f;
                addLine(origin - v * H, origin + v * H, kTorsionOrgLine);

                const QVector3D sCtr = origin + u * W;
                addLine(origin + v * H, sCtr + v * H, kTorsionOrgLine);
                addLine(origin - v * H, sCtr - v * H, kTorsionOrgLine);

                const float springZEnd = H * 0.6f;
                addLine(sCtr + v * H, sCtr + v * springZEnd, kTorsionOrgLine);
                addLine(sCtr - v * H, sCtr - v * springZEnd, kTorsionOrgLine);

                const int numZigZags = 6;
                const float step = (2.0f * springZEnd) / static_cast<float>(numZigZags);
                const float amp  = W * 0.25f;
                QVector3D prev = sCtr + v * springZEnd;
                for (int i = 1; i <= numZigZags; ++i)
                {
                    const float y = springZEnd - static_cast<float>(i) * step;
                    const float x = (i < numZigZags) ? ((i % 2 == 1) ? amp : -amp) : 0.0f;
                    const QVector3D cur = sCtr + v * y + u * x;
                    addLine(prev, cur, kTorsionOrgLine);
                    prev = cur;
                }

                if (j.dampingEnabled)
                {
                    const QVector3D dCtr = origin - u * W;
                    addLine(origin + v * H, dCtr + v * H, kTorsionOrgLine);
                    addLine(origin - v * H, dCtr - v * H, kTorsionOrgLine);
                    const float cHalfH = H * 0.3f;
                    const float cHalfW = W * 0.25f;
                    const float pHalfW = W * 0.15f;
                    addLine(dCtr - v * H, dCtr - v * cHalfH, kTorsionOrgLine);
                    addLine(dCtr - v * cHalfH - u * cHalfW, dCtr - v * cHalfH + u * cHalfW, kTorsionOrgLine);
                    addLine(dCtr - v * cHalfH - u * cHalfW, dCtr + v * cHalfH - u * cHalfW, kTorsionOrgLine);
                    addLine(dCtr - v * cHalfH + u * cHalfW, dCtr + v * cHalfH + u * cHalfW, kTorsionOrgLine);
                    addLine(dCtr + v * H, dCtr, kTorsionOrgLine);
                    addLine(dCtr - u * pHalfW, dCtr + u * pHalfW, kTorsionOrgLine);
                }
                break;
            }
            case JointGlyph3D::Kind::Bushing:
            {
                // 1:1 原版 buildBushingSymbol：双端内外同心安装环 + 两侧连接轴 + 橡胶端环 + 4 条正弦波纹柔性橡胶母线
                const float halfL       = s * 0.55f;
                const float outerR      = s * 0.44f;
                const float innerR      = s * 0.24f;
                const float rubberR     = s * 0.32f;
                const float rubberHalfL = s * 0.38f;
                const float corrugation = s * 0.055f;
                const float shaftL      = s * 0.30f;

                const QVector3D leftCtr  = origin - nAxis * halfL;
                const QVector3D rightCtr = origin + nAxis * halfL;
                addCircleUV(leftCtr,  u, v, outerR, kJointGoldLine, 28);
                addCircleUV(leftCtr,  u, v, innerR, kJointGoldLine, 24);
                addCircleUV(rightCtr, u, v, outerR, kJointGoldLine, 28);
                addCircleUV(rightCtr, u, v, innerR, kJointGoldLine, 24);

                addLine(leftCtr - nAxis * shaftL, leftCtr, kJointGoldLine);
                addLine(rightCtr, rightCtr + nAxis * shaftL, kJointGoldLine);

                addCircleUV(origin - nAxis * rubberHalfL, u, v, rubberR, kJointGoldLine, 24);
                addCircleUV(origin + nAxis * rubberHalfL, u, v, rubberR, kJointGoldLine, 24);

                for (int side = 0; side < 4; ++side)
                {
                    const float sideAng = 2.0f * kPiF * static_cast<float>(side) / 4.0f;
                    const QVector3D radial = u * std::cos(sideAng) + v * std::sin(sideAng);
                    QVector3D prev = origin - nAxis * rubberHalfL + radial * rubberR;
                    for (int i = 1; i <= 16; ++i)
                    {
                        const float t = static_cast<float>(i) / 16.0f;
                        const float axPos = -rubberHalfL + 2.0f * rubberHalfL * t;
                        const float rad = rubberR + corrugation * std::sin(4.0f * kPiF * t);
                        const QVector3D cur = origin + nAxis * axPos + radial * rad;
                        addLine(prev, cur, kJointGoldLine);
                        prev = cur;
                    }
                }
                break;
            }
            case JointGlyph3D::Kind::Gravity:
            {
                // 1:1 原版 createOrUpdateGravitySymbol：尾部三正交圆环质心球 + 重力加速度立体箭头 + 轻量三维 "G" 矢量标识
                const QVector3D gDir = nAxis;
                const QVector3D tailPos  = origin - gDir * (s * 0.62f);
                const QVector3D shaftEnd = origin + gDir * (s * 1.48f);
                const QVector3D tipPos   = shaftEnd + gDir * (s * 0.44f);
                const float ballR = s * 0.22f;

                addCircleUV(tailPos, u, v, ballR, kGravityOrgLine, 24);
                addCircleUV(tailPos, u, gDir, ballR, kGravityOrgLine, 24);
                addCircleUV(tailPos, v, gDir, ballR, kGravityOrgLine, 24);
                addLine(tailPos + gDir * ballR, shaftEnd, kGravityOrgLine);
                appendOrigConeHead(tipPos, gDir, u, v, s * 0.44f, s * 0.175f, kGravityOrgLine, kGravityOrgFace, 12);

                const QVector3D gCenter = tipPos + u * (s * 0.48f);
                const float gw = s * 0.155f;
                const float gh = s * 0.21f;
                addLine(gCenter + u * gw - gDir * (gh * 0.65f), gCenter - u * (gw * 0.7f) - gDir * gh, kGravityOrgLine);
                addLine(gCenter - u * (gw * 0.7f) - gDir * gh, gCenter - u * gw, kGravityOrgLine);
                addLine(gCenter - u * gw, gCenter - u * (gw * 0.7f) + gDir * gh, kGravityOrgLine);
                addLine(gCenter - u * (gw * 0.7f) + gDir * gh, gCenter + u * gw + gDir * gh, kGravityOrgLine);
                addLine(gCenter + u * gw + gDir * gh, gCenter + u * gw + gDir * (gh * 0.1f), kGravityOrgLine);
                addLine(gCenter + u * gw + gDir * (gh * 0.1f), gCenter + gDir * (gh * 0.1f), kGravityOrgLine);
                break;
            }
            case JointGlyph3D::Kind::MarkerTriad:
            {
                QVector3D xA = j.secondaryAxisWorld;
                if (xA.lengthSquared() < 1.0e-6f || std::abs(QVector3D::dotProduct(xA.normalized(), nAxis)) > 0.96f)
                    xA = u;
                else
                    xA = (xA - nAxis * QVector3D::dotProduct(xA, nAxis)).normalized();
                const QVector3D yA = QVector3D::crossProduct(nAxis, xA).normalized();
                const float L = s * 0.62f;
                addLine(origin, origin + xA * L,    packAbgr(232, 58, 58, 255));
                addLine(origin, origin + yA * L,    packAbgr(46, 184, 86, 255));
                addLine(origin, origin + nAxis * L, packAbgr(38, 126, 245, 255));
                addCircleUV(origin, xA, yA, s * 0.10f, kJointGoldLine, 16);
                break;
            }
            case JointGlyph3D::Kind::StrainProbe:
            {
                const uint32_t pCol  = packAbgr(242, 38, 82, 255);
                const uint32_t pFace = packAbgr(242, 38, 82, 217);
                addCircleUV(origin, u, v, s * 0.30f, pCol, 20);
                addLine(origin, origin + nAxis * (s * 0.72f), pCol);
                appendOrigConeHead(origin, -nAxis, u, v, s * 0.28f, s * 0.11f, pCol, pFace);
                break;
            }
            default:
            {
                addCircleUV(origin, u, v, s * 0.35f, kJointGoldLine, 24);
                addLine(origin - nAxis * (s * 0.5f), origin + nAxis * (s * 0.5f), kJointGoldLine);
                break;
            }
            }
        }

        // =====================================================================
        // 2. 1:1 原版体点弹簧阻尼器（buildTranslationalSpringSymbolByMarkersImpl：朝向相机的 6 半波锯齿弹簧 + 可选同轴 C-T 阻尼筒，蓝 0,128,255）
        // =====================================================================
        if (state.showMultibodySymbols)
        for (const auto& sp : state.springs)
        {
            const QVector3D posI = sp.endAWorld;
            const QVector3D posJ = sp.endBWorld;
            QVector3D forward = posJ - posI;
            const float length = forward.length();
            if (length < 1.0e-4f)
                continue;
            forward /= length;

            const QVector3D origin = (posI + posJ) * 0.5f;
            const float s = std::max(0.05f, sp.sceneScaleMm);
            const uint32_t col = packQColor(sp.color, 255);

            QVector3D viewDir = cameraEyeWorld - origin;
            if (viewDir.lengthSquared() > 1.0e-12f)
                viewDir.normalize();
            else
                viewDir = QVector3D(0.0f, 0.0f, 1.0f);

            QVector3D u = QVector3D::crossProduct(forward, viewDir);
            if (u.lengthSquared() < 1.0e-12f)
                u = QVector3D::crossProduct(forward, QVector3D(0.0f, 1.0f, 0.0f));
            if (u.lengthSquared() < 1.0e-12f)
                u = QVector3D::crossProduct(forward, QVector3D(1.0f, 0.0f, 0.0f));
            u.normalize();

            const float L         = length * 0.5f;
            const float effS      = std::min(s, length * 0.42f);
            const float leadLen   = std::min(effS * 0.38f, L * 0.24f);
            const float zigWidth  = std::max(1.0e-4f, L - leadLen);
            const float springAmp = effS * 0.24f;
            const int numZigZags  = 6;
            const float step      = (2.0f * zigWidth) / static_cast<float>(numZigZags);

            std::vector<QVector3D> pts;
            pts.push_back(posI);
            pts.push_back(posI + forward * leadLen);
            for (int i = 1; i < numZigZags; ++i)
            {
                const float x = -zigWidth + static_cast<float>(i) * step;
                const float y = (i % 2 == 1) ? -springAmp : springAmp;
                pts.push_back(origin + forward * x + u * y);
            }
            pts.push_back(posJ - forward * leadLen);
            pts.push_back(posJ);
            for (std::size_t i = 0; i + 1 < pts.size(); ++i)
                addLine(pts[i], pts[i + 1], col);

            if (sp.dampingEnabled)
            {
                const float cBaseX  = -L * 0.40f;
                const float cOpenX  =  L * 0.40f;
                const float cylW    =  effS * 0.36f;
                const float pistonW =  effS * 0.22f;
                addLine(posI, origin + forward * cBaseX, col);
                addLine(origin + forward * cBaseX + u * cylW, origin + forward * cBaseX - u * cylW, col);
                addLine(origin + forward * cBaseX + u * cylW, origin + forward * cOpenX + u * cylW, col);
                addLine(origin + forward * cBaseX - u * cylW, origin + forward * cOpenX - u * cylW, col);
                addLine(posJ, origin, col);
                addLine(origin + u * pistonW, origin - u * pistonW, col);
            }
        }

        // =====================================================================
        // 3. 1:1 原版载荷力与力矩符号（mMotionVectorSymbolHelper：力=作用点圆十字+四棱锥箭头；力矩=300° 缺口圆弧+切向箭头+中心圆与轴，金褐 204,153,0）
        // =====================================================================
        if (state.showMultibodySymbols)
        for (const auto& fv : state.forceVectors)
        {
            if (fv.directionWorld.lengthSquared() <= 1.0e-8f)
                continue;
            QVector3D u, v;
            const QVector3D n = buildRightHandBasis(fv.directionWorld, u, v);
            const float scale = (fv.sceneScaleMm > 1.0e-4f) ? fv.sceneScaleMm : std::max(0.3f, fv.lengthMm / 1.55f);
            const uint32_t col = packQColor(fv.color, 255);
            const QVector3D origin = fv.originWorld;

            if (!fv.isTorque)
            {
                const float arrowLen = scale * 1.60f;
                const float headLen  = scale * 0.40f;
                const float headWid  = scale * 0.19f;
                const float ptR      = scale * 0.13f;

                const QVector3D tip        = origin + n * arrowLen;
                const QVector3D headCenter = tip - n * headLen;
                const QVector3D b0 = headCenter + u * headWid;
                const QVector3D b1 = headCenter + v * headWid;
                const QVector3D b2 = headCenter - u * headWid;
                const QVector3D b3 = headCenter - v * headWid;
                addCircleUV(origin, u, v, ptR, col, 20);
                addLine(origin - u * (ptR * 1.25f), origin + u * (ptR * 1.25f), col);
                addLine(origin - v * (ptR * 1.25f), origin + v * (ptR * 1.25f), col);
                addLine(origin, tip, col);
                addLine(tip, b0, col);
                addLine(tip, b2, col);
                addLine(tip, b1, col);
                addLine(tip, b3, col);
                addLine(b0, b1, col);
                addLine(b1, b2, col);
                addLine(b2, b3, col);
                addLine(b3, b0, col);
            }
            else
            {
                const float radius   = scale * 0.62f;
                const float centerR  = scale * 0.09f;
                const float axisHalf = scale * 0.25f;
                const float headLen  = scale * 0.25f;
                const float headWid  = scale * 0.14f;

                const float startAng = 30.0f * kPiF / 180.0f;
                const float sweepAng = 300.0f * kPiF / 180.0f;
                QVector3D prev = origin + u * (radius * std::cos(startAng)) + v * (radius * std::sin(startAng));
                for (int i = 1; i <= 38; ++i)
                {
                    const float ang = startAng + sweepAng * (static_cast<float>(i) / 38.0f);
                    const QVector3D cur = origin + u * (radius * std::cos(ang)) + v * (radius * std::sin(ang));
                    addLine(prev, cur, col);
                    prev = cur;
                }
                const float endAng = startAng + sweepAng;
                const QVector3D radial = u * std::cos(endAng) + v * std::sin(endAng);
                QVector3D tangent = QVector3D::crossProduct(n, radial);
                if (tangent.lengthSquared() > 1.0e-12f)
                    tangent.normalize();
                const QVector3D tip = origin + radial * radius;
                const QVector3D headCenter = tip - tangent * headLen;
                addLine(tip, headCenter + radial * headWid, col);
                addLine(tip, headCenter - radial * headWid, col);
                addCircleUV(origin, u, v, centerR, col, 18);
                addLine(origin - n * axisHalf, origin + n * axisHalf, col);
            }
        }

        // =====================================================================
        // 3b. 两端点跨接符号（机电液伸缩液压缸/EHA/EMA、只拉绳索、单边止挡、测距传感器与干涉最近点连线）
        // =====================================================================
        for (const auto& sg : state.spanGlyphs)
        {
            // 动画回放关闭多体符号时，仅保留显式开启的干涉最近点连线，隐藏液压缸/绳索/止挡/测距符号
            if (!state.showMultibodySymbols && sg.kind != SpanOverlayGlyph3D::Kind::ClearanceVector)
                continue;

            const QVector3D span = sg.pointBWorld - sg.pointAWorld;
            const float L = span.length();
            if (L <= 1.0e-3f)
                continue;
            const QVector3D dir = span / L;
            QVector3D u, v;
            buildRightHandBasis(dir, u, v);
            const uint32_t col  = packQColor(sg.color, 255);
            const uint32_t fCol = packQColor(sg.color, 217);
            const float s = std::max(0.05f, sg.scaleMm);

            if (sg.kind == SpanOverlayGlyph3D::Kind::HydraulicCylinder)
            {
                const float cylR = std::min(s * 0.28f, L * 0.22f);
                const float rodR = cylR * 0.38f;
                const QVector3D cylSt = sg.pointAWorld + dir * (L * 0.12f);
                const QVector3D cylEn = sg.pointAWorld + dir * (L * 0.58f);
                const QVector3D pstPos = sg.pointAWorld + dir * (L * 0.44f);
                addLine(sg.pointAWorld, cylSt, col);
                addCircleUV(sg.pointAWorld, u, v, cylR * 0.42f, col, 16);
                addCircleUV(sg.pointBWorld, u, v, cylR * 0.42f, col, 16);
                addCircleUV(cylSt, u, v, cylR, col, 24);
                addCircleUV(cylEn, u, v, cylR, col, 24);
                addLine(cylSt + u * cylR, cylEn + u * cylR, col);
                addLine(cylSt - u * cylR, cylEn - u * cylR, col);
                addLine(cylSt + v * cylR, cylEn + v * cylR, col);
                addLine(cylSt - v * cylR, cylEn - v * cylR, col);
                addCircleUV(pstPos, u, v, cylR * 0.86f, col, 20);
                addCircleUV(cylEn, u, v, rodR, col, 16);
                addLine(pstPos + u * rodR, sg.pointBWorld + u * rodR, col);
                addLine(pstPos - u * rodR, sg.pointBWorld - u * rodR, col);
                addLine(pstPos, sg.pointBWorld, col);
            }
            else if (sg.kind == SpanOverlayGlyph3D::Kind::TensionCable)
            {
                const uint32_t effLineCol = sg.isSlack ? packAbgr(135, 148, 168, 200) : col;
                addCircleUV(sg.pointAWorld, u, v, s * 0.12f, effLineCol, 16);
                addCircleUV(sg.pointBWorld, u, v, s * 0.12f, effLineCol, 16);
                if (sg.isSlack)
                {
                    // 松弛状态采用虚线，明确提示单边拉索当前处于卸载/余量状态
                    const int dashCount = std::clamp(static_cast<int>(L / std::max(4.0f, s * 0.18f)), 6, 28);
                    for (int di = 0; di < dashCount; di += 2)
                    {
                        const float f0 = static_cast<float>(di) / static_cast<float>(dashCount);
                        const float f1 = std::min(1.0f, static_cast<float>(di + 1) / static_cast<float>(dashCount));
                        addLine(sg.pointAWorld + dir * (L * f0), sg.pointAWorld + dir * (L * f1), effLineCol);
                    }
                }
                else
                {
                    addLine(sg.pointAWorld, sg.pointBWorld, effLineCol);
                    appendOrigConeHead(sg.pointAWorld + dir * (L * 0.28f), dir, u, v, s * 0.20f, s * 0.08f, effLineCol, fCol);
                    appendOrigConeHead(sg.pointBWorld - dir * (L * 0.28f), -dir, u, v, s * 0.20f, s * 0.08f, effLineCol, fCol);
                }
                if (sg.isPreloaded && L > s * 0.35f)
                {
                    // 预紧花篮螺丝套筒符号：标识初始预张力加载模式
                    const QVector3D mid = 0.5f * (sg.pointAWorld + sg.pointBWorld);
                    const float tbHalf = std::min(L * 0.12f, s * 0.24f);
                    const float tbRad = s * 0.08f;
                    const uint32_t tbCol = packAbgr(245, 158, 11, 235);
                    appendCylinderSolid(outSolidTris, mid - dir * tbHalf, mid + dir * tbHalf, tbRad, tbCol, 12);
                    addCircleUV(mid - dir * tbHalf, u, v, tbRad * 1.15f, effLineCol, 16);
                    addCircleUV(mid + dir * tbHalf, u, v, tbRad * 1.15f, effLineCol, 16);
                }
            }
            else if (sg.kind == SpanOverlayGlyph3D::Kind::SoftStop)
            {
                const QVector3D mid = 0.5f * (sg.pointAWorld + sg.pointBWorld);
                const float plateW = s * 0.36f;
                addLine(sg.pointAWorld, mid - dir * (s * 0.06f), col);
                addLine(mid - u * plateW, mid + u * plateW, col);
                addLine(mid - v * plateW, mid + v * plateW, col);
                for (int hi = -2; hi <= 2; ++hi)
                {
                    const QVector3D hb = mid + u * (plateW * 0.45f * static_cast<float>(hi));
                    addLine(hb, hb + dir * (s * 0.16f) + u * (s * 0.10f), col);
                }
                addCircleUV(sg.pointBWorld, u, v, s * 0.12f, col, 16);
            }
            else if (sg.kind == SpanOverlayGlyph3D::Kind::DistanceSensor ||
                     sg.kind == SpanOverlayGlyph3D::Kind::GearCouplingLink)
            {
                const int dashes = 13;
                for (int i = 0; i < dashes; i += 2)
                {
                    const float t0 = static_cast<float>(i) / static_cast<float>(dashes);
                    const float t1 = static_cast<float>(i + 1) / static_cast<float>(dashes);
                    addLine(sg.pointAWorld + span * t0, sg.pointAWorld + span * t1, col);
                }
                addCircleUV(sg.pointAWorld, u, v, s * 0.11f, col, 16);
                addCircleUV(sg.pointBWorld, u, v, s * 0.11f, col, 16);
            }
            else if (sg.kind == SpanOverlayGlyph3D::Kind::ClearanceVector)
            {
                addLine(sg.pointAWorld, sg.pointBWorld, col);
                appendOctaBeacon(outSolidTris, sg.pointAWorld, s * 0.14f, fCol);
                appendOctaBeacon(outSolidTris, sg.pointBWorld, s * 0.14f, fCol);
            }
        }

        // 3c. 柔性线缆（16 边形光滑管体 + 1D FEA 节点离散环）与滑轮拉索（三维凹槽轮盘 + 包角缆绳）
        // 截面和管体参加实体深度测试，编辑定位和节点标记仍绘制为符号。
        auto& skin = cableSurfaces ? *cableSurfaces : outSolidTris;
        auto appendSmoothTubeChain = [&](const std::vector<QVector3D>& pts, float radiusMm, uint32_t solidCol) {
            const int n = static_cast<int>(pts.size());
            if (n < 2 || radiusMm <= 1.0e-4f)
                return;
            constexpr int kSlices = 16;
            QVector3D tPrev = pts[1] - pts[0];
            QVector3D u, v;
            tPrev = buildRightHandBasis(tPrev, u, v);
            std::vector<QVector3D> prevRing(kSlices);
            for (int k = 0; k < kSlices; ++k)
            {
                const float a = (2.0f * kPiF * static_cast<float>(k)) / static_cast<float>(kSlices);
                prevRing[k] = pts[0] + (std::cos(a) * u + std::sin(a) * v) * radiusMm;
            }
            auto coverEnd = [&](const QVector3D& center, const QVector3D& normal, bool start) {
                for (int k = 0; k < kSlices; ++k)
                {
                    const int next = (k + 1) % kSlices;
                    for (const auto& pt : {center, prevRing[start ? next : k], prevRing[start ? k : next]})
                        skin.push_back({pt.x(), pt.y(), pt.z(), normal.x(), normal.y(), normal.z(), solidCol, 0.0f, 0.0f});
                }
            };
            coverEnd(pts.front(), -tPrev, true);
            for (int i = 1; i < n; ++i)
            {
                QVector3D tCur = (i + 1 < n) ? (pts[i + 1] - pts[i - 1]) : (pts[i] - pts[i - 1]);
                if (tCur.lengthSquared() <= 1.0e-10f)
                    tCur = tPrev;
                else
                    tCur.normalize();
                const QVector3D axis = QVector3D::crossProduct(tPrev, tCur);
                const float sinA = axis.length();
                if (sinA > 1.0e-5f)
                {
                    const float cosA = std::clamp(QVector3D::dotProduct(tPrev, tCur), -1.0f, 1.0f);
                    const QQuaternion dq = QQuaternion::fromAxisAndAngle(axis / sinA, qRadiansToDegrees(std::atan2(sinA, cosA)));
                    u = dq.rotatedVector(u);
                }
                v = QVector3D::crossProduct(tCur, u).normalized();
                u = QVector3D::crossProduct(v, tCur).normalized();
                tPrev = tCur;

                std::vector<QVector3D> curRing(kSlices);
                for (int k = 0; k < kSlices; ++k)
                {
                    const float a = (2.0f * kPiF * static_cast<float>(k)) / static_cast<float>(kSlices);
                    curRing[k] = pts[i] + (std::cos(a) * u + std::sin(a) * v) * radiusMm;
                }
                for (int k = 0; k < kSlices; ++k)
                {
                    const int kn = (k + 1) % kSlices;
                    const QVector3D n0 = (prevRing[k] - pts[i - 1]).normalized();
                    const QVector3D n1 = (prevRing[kn] - pts[i - 1]).normalized();
                    const QVector3D n2 = (curRing[kn] - pts[i]).normalized();
                    const QVector3D n3 = (curRing[k] - pts[i]).normalized();
                    skin.push_back({prevRing[k].x(),  prevRing[k].y(),  prevRing[k].z(),  n0.x(), n0.y(), n0.z(), solidCol, 0.0f, 0.0f});
                    skin.push_back({curRing[k].x(),   curRing[k].y(),   curRing[k].z(),   n3.x(), n3.y(), n3.z(), solidCol, 0.0f, 0.0f});
                    skin.push_back({curRing[kn].x(),  curRing[kn].y(),  curRing[kn].z(),  n2.x(), n2.y(), n2.z(), solidCol, 0.0f, 0.0f});
                    skin.push_back({prevRing[k].x(),  prevRing[k].y(),  prevRing[k].z(),  n0.x(), n0.y(), n0.z(), solidCol, 0.0f, 0.0f});
                    skin.push_back({curRing[kn].x(),  curRing[kn].y(),  curRing[kn].z(),  n2.x(), n2.y(), n2.z(), solidCol, 0.0f, 0.0f});
                    skin.push_back({prevRing[kn].x(), prevRing[kn].y(), prevRing[kn].z(), n1.x(), n1.y(), n1.z(), solidCol, 0.0f, 0.0f});
                }
                prevRing.swap(curRing);
            }
            coverEnd(pts.back(), tPrev, false);
        };

        if (state.showMultibodySymbols)
        {
            for (const auto& cr : state.cableRoutes)
            {
                const float rVis = cr.radiusMm;
                const uint32_t bodyCol = cr.toleranceEnvelope ? packAbgr(37, 151, 165, 248) : cr.selected
                    ? packAbgr(249, 115, 22, 238)
                    : (cr.bendWarning
                        ? packAbgr(245, 158, 11, 236)
                        : (cr.isBranch ? packAbgr(16, 131, 139, 238) : cr.isAncf ? packAbgr(14, 132, 199, 232) : packAbgr(45, 96, 178, 232)));
                if (cr.sectionTriangles.empty())
                    appendSmoothTubeChain(cr.centerlinePoints, rVis, bodyCol);
                else
                {
                    const auto& vertices = cr.sectionTriangles;
                    for (size_t i = 0; i + 2 < vertices.size(); i += 3)
                    {
                        const auto n = QVector3D::normal(vertices[i], vertices[i + 1], vertices[i + 2]);
                        if (n.isNull())
                            continue;
                        for (size_t j = i; j < i + 3; ++j)
                        {
                            const auto& p = vertices[j];
                            skin.push_back({p.x(), p.y(), p.z(), n.x(), n.y(), n.z(), bodyCol, 0.0f, 0.0f});
                        }
                    }
                }
                if (!cr.selected || cr.toleranceEnvelope)
                    continue;

                const uint32_t clampCol = packAbgr(71, 85, 105, 245);
                const uint32_t edgeDark = packAbgr(30, 41, 59, 255);
                if (cr.centerlinePoints.size() >= 2)
                {
                    const QVector3D d0 = (cr.centerlinePoints[1] - cr.centerlinePoints[0]).normalized();
                    const QVector3D d1 = (cr.centerlinePoints.back() - cr.centerlinePoints[cr.centerlinePoints.size() - 2]).normalized();
                    if (!cr.freeI)
                        appendCylinderSolid(outSolidTris, cr.anchorI - d0 * (rVis * 1.4f), cr.anchorI + d0 * (rVis * 1.4f), rVis * 1.45f, clampCol, 14);
                    if (!cr.freeJ)
                        appendCylinderSolid(outSolidTris, cr.anchorJ - d1 * (rVis * 1.4f), cr.anchorJ + d1 * (rVis * 1.4f), rVis * 1.45f, clampCol, 14);
                }
                for (const auto& cp : cr.clampPoints)
                    appendOctaBeacon(outSolidTris, cp, rVis * 1.55f, packAbgr(234, 88, 12, 235));

                const uint32_t nodeCol = packAbgr(250, 204, 21, 255);
                for (std::size_t ni = 0; ni < cr.feaNodePoints.size(); ++ni)
                {
                    const QVector3D& pt = cr.feaNodePoints[ni];
                    const QVector3D tang = (ni + 1 < cr.feaNodePoints.size())
                        ? (cr.feaNodePoints[ni + 1] - pt)
                        : ((ni > 0) ? (pt - cr.feaNodePoints[ni - 1]) : QVector3D(1, 0, 0));
                    addCircleNormal(pt, tang, rVis * 1.18f, (ni == 0 || ni + 1 == cr.feaNodePoints.size()) ? edgeDark : nodeCol, 16);
                }
            }

            for (const auto& pc : state.pulleyCables)
            {
                const float rVis = std::max(0.5f, pc.cableRadiusMm);
                const uint32_t strandCol = pc.selected
                    ? packAbgr(249, 115, 22, 240)
                    : (pc.isSlack ? packAbgr(148, 163, 184, 195) : packAbgr(202, 58, 49, 240));
                if (pc.isSlack && pc.cablePathPoints.size() >= 2)
                {
                    for (std::size_t pi = 1; pi < pc.cablePathPoints.size(); ++pi)
                        addLine(pc.cablePathPoints[pi - 1], pc.cablePathPoints[pi], strandCol);
                }
                else
                {
                    appendSmoothTubeChain(pc.cablePathPoints, rVis, strandCol);
                }

                const uint32_t anchorCol = packAbgr(51, 65, 85, 240);
                appendOctaBeacon(outSolidTris, pc.anchorI, rVis * 2.1f, anchorCol);
                appendOctaBeacon(outSolidTris, pc.anchorJ, rVis * 2.1f, anchorCol);

                const uint32_t rimCol = pc.selected ? packAbgr(249, 115, 22, 235) : packAbgr(148, 163, 184, 225);
                const uint32_t grooveCol = packAbgr(71, 85, 105, 235);
                const uint32_t lineCol = pc.selected ? packAbgr(234, 88, 12, 255) : packAbgr(30, 41, 59, 255);
                for (const auto& pl : pc.pulleys)
                {
                    const float R = std::max(1.0f, pl.radiusMm);
                    QVector3D pu, pv;
                    const QVector3D ax = buildRightHandBasis(pl.axis, pu, pv);
                    const float halfW = std::max(rVis * 1.4f, R * 0.22f);
                    // 三维带凹槽滑轮实体：两侧挡边法兰 + 中心凹槽 + 中心轴销
                    appendCylinderSolid(outSolidTris, pl.center - ax * halfW, pl.center - ax * (halfW * 0.45f), R * 1.18f, rimCol, 24);
                    appendCylinderSolid(outSolidTris, pl.center + ax * (halfW * 0.45f), pl.center + ax * halfW, R * 1.18f, rimCol, 24);
                    appendCylinderSolid(outSolidTris, pl.center - ax * (halfW * 0.45f), pl.center + ax * (halfW * 0.45f), R * 0.96f, grooveCol, 24);
                    appendCylinderSolid(outSolidTris, pl.center - ax * (halfW * 1.45f), pl.center + ax * (halfW * 1.45f), R * 0.30f, anchorCol, 14);
                    addCircleUV(pl.center - ax * halfW, pu, pv, R * 1.18f, lineCol, 28);
                    addCircleUV(pl.center + ax * halfW, pu, pv, R * 1.18f, lineCol, 28);
                    addLine(pl.center - pu * R, pl.center + pu * R, lineCol);
                    addLine(pl.center - pv * R, pl.center + pv * R, lineCol);

                    const float fMag = pl.reactionForceN.length();
                    if (fMag > 1.0e-3f)
                    {
                        const QVector3D fDir = pl.reactionForceN / fMag;
                        QVector3D fu, fv;
                        buildRightHandBasis(fDir, fu, fv);
                        const float arrowL = std::clamp(R * 2.2f, 18.0f, 65.0f);
                        const QVector3D tip = pl.center + fDir * arrowL;
                        const uint32_t fLineCol = packAbgr(220, 38, 38, 255);
                        const uint32_t fFaceCol = packAbgr(239, 68, 68, 225);
                        addLine(pl.center, tip, fLineCol);
                        appendOrigConeHead(tip, fDir, fu, fv, arrowL * 0.28f, arrowL * 0.11f, fLineCol, fFaceCol);
                    }
                }
            }
        }

        // 4. 运动体质心 / 测点三维空间轨迹曲线与当前时刻亮标
        for (const auto& tr : state.trajectories)
        {
            if (tr.points.size() < 2)
                continue;
            const uint32_t lineCol = packQColor(tr.color, 240);
            for (std::size_t i = 1; i < tr.points.size(); ++i)
                addLine(tr.points[i - 1], tr.points[i], lineCol);

            if (tr.activePointIndex >= 0 && static_cast<std::size_t>(tr.activePointIndex) < tr.points.size())
            {
                appendOctaBeacon(outSolidTris, tr.points[static_cast<std::size_t>(tr.activePointIndex)],
                                 2.4f, packAbgr(255, 82, 118, 230));
            }
        }

        // 5. 柔性体峰值动应力热点三维菱形信标
        for (const auto& fb : state.deformedFlexBatches)
        {
            if (fb.hasHotspot)
            {
                appendOctaBeacon(outSolidTris, fb.hotspotWorldPos, 2.8f, packAbgr(255, 36, 92, 230));
            }
        }

        // 6. 动态间隙与干涉叠层：实测穿透红区三角面片 + 干涉局部三维红色定位线框
        if (state.clearanceOverlay.active)
        {
            const auto& co = state.clearanceOverlay;
            if (!co.overlapSolidTris.empty())
            {
                outSolidTris.insert(outSolidTris.end(),
                                    co.overlapSolidTris.begin(),
                                    co.overlapSolidTris.end());
            }
            if (co.isInterference && co.focusBounds.isValid())
            {
                const float diag = std::max(co.focusBounds.diagonal(), 6.0f);
                const float pad = std::clamp(diag * 0.08f, 1.5f, 14.0f);
                const QVector3D mn = co.focusBounds.minPt - QVector3D(pad, pad, pad);
                const QVector3D mx = co.focusBounds.maxPt + QVector3D(pad, pad, pad);
                const QVector3D c000(mn.x(), mn.y(), mn.z());
                const QVector3D c100(mx.x(), mn.y(), mn.z());
                const QVector3D c110(mx.x(), mx.y(), mn.z());
                const QVector3D c010(mn.x(), mx.y(), mn.z());
                const QVector3D c001(mn.x(), mn.y(), mx.z());
                const QVector3D c101(mx.x(), mn.y(), mx.z());
                const QVector3D c111(mx.x(), mx.y(), mx.z());
                const QVector3D c011(mn.x(), mx.y(), mx.z());
                const uint32_t redBoxCol = packAbgr(232, 24, 40, 245);
                addLine(c000, c100, redBoxCol); addLine(c100, c110, redBoxCol);
                addLine(c110, c010, redBoxCol); addLine(c010, c000, redBoxCol);
                addLine(c001, c101, redBoxCol); addLine(c101, c111, redBoxCol);
                addLine(c111, c011, redBoxCol); addLine(c011, c001, redBoxCol);
                addLine(c000, c001, redBoxCol); addLine(c100, c101, redBoxCol);
                addLine(c110, c111, redBoxCol); addLine(c010, c011, redBoxCol);
            }
        }
    }

    QImage MxPostOverlayBuilder::renderLegendHudImage(const ContourLegendHudState& hud,
                                                      bool darkTheme,
                                                      int viewportHeightPx)
    {
        if (!hud.visible)
            return QImage();

        // 1:1 对齐原版 m3DChartView::applyColormapLegendStyle (R59 规范)：
        // 思源黑体 Regular 全行非粗体 (400) / 17px 逻辑像素 / 无背景卡片边框直接悬浮视口 /
        // 色带默认 17x199 / 分级时按实际色阶绘制 / 刻度文字净距 25px / 无刻度短线 / 浅色纯黑文本。
        static const QString s_r59LegendFamily = []() -> QString {
            const QString appDir = QCoreApplication::applicationDirPath();
            for (const QString& rel : {QStringLiteral("SourceHanSansSC-Regular.otf"),
                                       QStringLiteral("../../resources/fonts/SourceHanSansSC-Regular.otf"),
                                       QStringLiteral("SourceHanSansSC-Normal.otf")})
            {
                const QString p = QDir(appDir).filePath(rel);
                if (QFileInfo::exists(p))
                {
                    const int id = QFontDatabase::addApplicationFont(p);
                    if (id >= 0)
                    {
                        const QStringList fams = QFontDatabase::applicationFontFamilies(id);
                        if (!fams.isEmpty())
                            return fams.first();
                    }
                }
            }
            QFontDatabase db;
            const QStringList allFams = db.families();
            for (const char* candRaw : {"Source Han Sans SC",
                                        "\xE6\x80\x9D\xE6\xBA\x90\xE9\xBB\x91\xE4\xBD\x93",
                                        "Source Han Sans CN"})
            {
                const QString cand = QString::fromUtf8(candRaw);
                for (const QString& f : allFams)
                {
                    if (f.compare(cand, Qt::CaseInsensitive) == 0)
                        return f;
                }
            }
            return MxFunctions::UiMetrics::uiFontFamily();
        }();

        const double scale = std::clamp(static_cast<double>(viewportHeightPx) / 1000.0, 0.90, 1.65);
        const int fontPx   = std::max(15, static_cast<int>(std::lround(17.0 * scale)));

        QFont legendFont(s_r59LegendFamily);
        legendFont.setPixelSize(fontPx);
        legendFont.setBold(false);
        legendFont.setWeight(QFont::Normal);
        legendFont.setStyleStrategy(QFont::PreferAntialias);
        const QFontMetrics fm(legendFont);

        const QString fullTitle = (hud.unitText.isEmpty() || hud.unitText == QLatin1String("-"))
            ? hud.quantityTitle
            : QStringLiteral("%1 %2").arg(hud.quantityTitle, hud.unitText);

        const double maxAbs = std::max(std::abs(static_cast<double>(hud.maxValue)),
                                       std::abs(static_cast<double>(hud.minValue)));
        const bool useFixed4 = (maxAbs >= 1.0e-2 && maxAbs < 1.0e4) || (maxAbs < 1.0e-20);
        const bool percentRange=hud.unitText==QLatin1String("%") && hud.minValue==0.f && hud.maxValue==100.f;
        auto formatR59Tick = [useFixed4,percentRange](double v) -> QString {
            if (percentRange) return QString::number(v,'f',1);
            if (std::abs(v) < 1.0e-15)
                v = 0.0;
            return useFixed4 ? QString::number(v, 'f', 4)
                             : QString::number(v, 'E', 4);
        };

        const int kDivisions = hud.discreteBands ? std::clamp(hud.bandCount,2,64) : (percentRange ? 8 : 9);
        const int kTickCount = kDivisions + 1;
        int maxTickTextW = 0;
        QStringList tickLabels;
        tickLabels.reserve(kTickCount);
        for (int k = 0; k < kTickCount; ++k)
        {
            const double fracFromTop = static_cast<double>(k) / static_cast<double>(kDivisions);
            const double val = static_cast<double>(hud.maxValue) * (1.0 - fracFromTop)
                             + static_cast<double>(hud.minValue) * fracFromTop;
            const QString s = formatR59Tick(val);
            tickLabels.push_back(s);
            maxTickTextW = std::max(maxTickTextW, fm.horizontalAdvance(s));
        }

        const int padLeft  = static_cast<int>(std::lround(8.0 * scale));
        const int padTop   = static_cast<int>(std::lround(6.0 * scale));
        const int titleH   = fm.height() + static_cast<int>(std::lround(4.0 * scale));
        const int titleGap = static_cast<int>(std::lround(10.0 * scale));
        const int barW     = std::max(14, static_cast<int>(std::lround(17.0 * scale)));
        const int barH     = std::max(kDivisions * (fm.height()+1), static_cast<int>(std::lround(199.0 * scale)));
        const int textGap  = std::max(18, static_cast<int>(std::lround(25.0 * scale)));
        const int barX     = padLeft;
        const int barTop   = padTop + titleH + titleGap;
        const int textX    = barX + barW + textGap;

        const int cardW = std::max(padLeft + fm.horizontalAdvance(fullTitle) + 16,
                                   textX + maxTickTextW + 16);
        const int cardH = barTop + barH + fm.height() / 2 + 10;

        QImage img(cardW, cardH, QImage::Format_RGBA8888);
        img.fill(Qt::transparent);

        QPainter p(&img);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);
        p.setFont(legendFont);

        const QColor textCol = darkTheme ? QColor(237, 242, 247) : QColor(0, 0, 0);
        // 局部放大后零件会移到色标下方。只在字形边缘加反差，保留透明背景和原字体。
        const auto label=[&](const QRect& box,const QString& s) {
            constexpr int align=Qt::AlignLeft | Qt::AlignVCenter;
            p.setPen(darkTheme ? QColor(0,0,0,170) : QColor(255,255,255,180));
            for (int y=-1;y<=1;++y)
                for (int x=-1;x<=1;++x)
                    if (x || y) p.drawText(box.translated(x,y),align,s);
            p.setPen(textCol);
            p.drawText(box,align,s);
        };
        label(QRect(padLeft, padTop, cardW - padLeft - 4, titleH),fullTitle);

        if (hud.discreteBands)
        {
            for (int b = 0; b < kDivisions; ++b)
            {
                const double t = static_cast<double>(kDivisions - 1 - b) / static_cast<double>(kDivisions - 1);
                const int y0 = barTop + (b * barH) / kDivisions;
                const int y1 = barTop + ((b + 1) * barH) / kDivisions;
                p.fillRect(QRect(barX, y0, barW, std::max(1, y1 - y0)),
                           sampleContourColormap(t, hud.colormap, false, kDivisions));
            }
        }
        else
        {
            for (int py = 0; py < barH; ++py)
            {
                const double t = 1.0 - static_cast<double>(py) / static_cast<double>(std::max(1, barH - 1));
                p.fillRect(QRect(barX, barTop + py, barW, 1),
                           sampleContourColormap(t, hud.colormap, false, kDivisions));
            }
        }

        // 确保刻度值与离散色带的边界一致。
        const int textH = fm.height() + 2;
        p.setPen(textCol);
        for (int k = 0; k < kTickCount; ++k)
        {
            const double fracFromTop = static_cast<double>(k) / static_cast<double>(kDivisions);
            const int ty = barTop + static_cast<int>(std::lround(fracFromTop * barH));
            label(QRect(textX, ty - textH / 2, cardW - textX - 2, textH),tickLabels[k]);
        }

        p.end();
        return img;
    }
}
