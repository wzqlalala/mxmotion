#include "RenderBgfx/MxPostOverlayTypes.h"

#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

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
        std::vector<MxGeo::RenderEdgeVertex>& outWireLines)
    {
        const int nNodes = static_cast<int>(deformedWorldXyz.size() / 3);
        if (nNodes < 3 || static_cast<int>(nodalScalars.size()) < nNodes)
            return;

        const double span = std::max(1.0e-9, static_cast<double>(maxScalar - minScalar));
        std::vector<uint32_t> nodeColors(static_cast<std::size_t>(nNodes));
        for (int i = 0; i < nNodes; ++i)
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
        if (nTets > 0)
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

        const uint32_t wireCol = packAbgr(28, 38, 52, 86);
        outSolidTris.reserve(outSolidTris.size() + drawTris.size() * 3);
        if (generateWireframe)
            outWireLines.reserve(outWireLines.size() + drawTris.size() * 6);

        for (const auto& tri : drawTris)
        {
            const QVector3D p[3] = {nodePos(tri[0]), nodePos(tri[1]), nodePos(tri[2])};
            QVector3D faceN = QVector3D::crossProduct(p[1] - p[0], p[2] - p[0]);
            if (faceN.lengthSquared() <= 1.0e-12f)
                continue;
            faceN.normalize();

            for (int k = 0; k < 3; ++k)
            {
                const int vi = tri[static_cast<std::size_t>(k)];
                QVector3D vn = smoothNormals[static_cast<std::size_t>(vi)];
                // 若折角大于 42°，采用面法向避免棱边假黑影
                if (QVector3D::dotProduct(vn, faceN) < 0.74f)
                    vn = faceN;
                outSolidTris.push_back({
                    p[k].x(), p[k].y(), p[k].z(),
                    vn.x(), vn.y(), vn.z(),
                    nodeColors[static_cast<std::size_t>(vi)],
                    0.0f, 0.0f
                });
            }

            if (generateWireframe)
            {
                pushLine(outWireLines, p[0], p[1], wireCol);
                pushLine(outWireLines, p[1], p[2], wireCol);
                pushLine(outWireLines, p[2], p[0], wireCol);
            }
        }
    }

    void MxPostOverlayBuilder::buildMultibodySymbolPrimitives(
        const UnifiedPostRenderState& state,
        std::vector<MxGeo::RenderSolidVertex>& outSolidTris,
        std::vector<MxGeo::RenderEdgeVertex>& outEdgeLines)
    {
        if (!state.showMultibodySymbols)
            return;

        // 1. 运动副三维符号（旋转副轴承套 + 旋转环、移动副滑块导轨、球副、固定副）
        for (const auto& j : state.jointGlyphs)
        {
            const QVector3D ax = j.axisWorld.lengthSquared() > 1.0e-6f
                ? j.axisWorld.normalized()
                : QVector3D(0.0f, 0.0f, 1.0f);
            const float s = std::max(4.0f, j.scaleMm);
            const uint32_t bodyCol = j.highlighted
                ? packAbgr(255, 178, 36, 255)
                : packAbgr(42, 146, 232, 255);
            const uint32_t ringCol = j.highlighted
                ? packAbgr(255, 196, 56, 255)
                : packAbgr(24, 192, 224, 240);

            QVector3D u, v;
            buildOrthonormalBasis(ax, u, v);

            if (j.kind == JointGlyph3D::Kind::Revolute || j.kind == JointGlyph3D::Kind::Cylindrical)
            {
                appendCylinderSolid(outSolidTris, j.originWorld - ax * (0.42f * s), j.originWorld + ax * (0.42f * s),
                                    0.18f * s, bodyCol, 14);
                // 旋转环指示圈
                const int segs = 20;
                const float r = 0.36f * s;
                for (int i = 0; i < segs - 3; ++i)
                {
                    const float a0 = (2.0f * kPiF * static_cast<float>(i)) / static_cast<float>(segs);
                    const float a1 = (2.0f * kPiF * static_cast<float>(i + 1)) / static_cast<float>(segs);
                    pushLine(outEdgeLines,
                             j.originWorld + (std::cos(a0) * u + std::sin(a0) * v) * r,
                             j.originWorld + (std::cos(a1) * u + std::sin(a1) * v) * r,
                             ringCol);
                }
                pushLine(outEdgeLines, j.originWorld - ax * (0.70f * s), j.originWorld + ax * (0.70f * s), ringCol);
            }
            else if (j.kind == JointGlyph3D::Kind::Prismatic)
            {
                appendCylinderSolid(outSolidTris, j.originWorld - ax * (0.55f * s), j.originWorld + ax * (0.55f * s),
                                    0.11f * s, bodyCol, 4);
                appendConeSolid(outSolidTris, j.originWorld + ax * (0.55f * s), j.originWorld + ax * (0.82f * s),
                                0.20f * s, ringCol, 12);
                appendConeSolid(outSolidTris, j.originWorld - ax * (0.55f * s), j.originWorld - ax * (0.82f * s),
                                0.20f * s, ringCol, 12);
            }
            else if (j.kind == JointGlyph3D::Kind::Fixed)
            {
                const uint32_t fixCol = j.highlighted ? packAbgr(255, 168, 36, 255) : packAbgr(132, 148, 168, 255);
                appendOctaBeacon(outSolidTris, j.originWorld, 0.26f * s, fixCol);
                pushLine(outEdgeLines, j.originWorld - u * (0.4f * s), j.originWorld + u * (0.4f * s), fixCol);
                pushLine(outEdgeLines, j.originWorld - v * (0.4f * s), j.originWorld + v * (0.4f * s), fixCol);
            }
            else
            {
                appendOctaBeacon(outSolidTris, j.originWorld, 0.24f * s, bodyCol);
            }
        }

        // 2. 动态伸缩三维实体螺旋弹簧（随两端连接体实时拉压变形！）
        for (const auto& sp : state.springs)
        {
            const QVector3D span = sp.endBWorld - sp.endAWorld;
            const float L = span.length();
            if (L <= 1.0e-3f)
                continue;
            const QVector3D axis = span / L;
            QVector3D u, v;
            buildOrthonormalBasis(axis, u, v);

            const uint32_t col = sp.highlighted
                ? packAbgr(255, 192, 48, 255)
                : packQColor(sp.color);
            const float lead = std::min(0.12f * L, 5.0f);
            const QVector3D cStart = sp.endAWorld + axis * lead;
            const QVector3D cEnd   = sp.endBWorld - axis * lead;
            const float coilLen    = std::max(0.1f, L - 2.0f * lead);
            const float wireRad    = std::clamp(sp.coilRadiusMm * 0.17f, 0.45f, 2.2f);
            const int turns        = std::clamp(sp.coilTurns, 3, 24);
            const int totalSegs    = turns * 14;

            appendCylinderSolid(outSolidTris, sp.endAWorld, cStart, wireRad, col, 8);
            QVector3D prev = cStart;
            for (int i = 0; i <= totalSegs; ++i)
            {
                const float frac = static_cast<float>(i) / static_cast<float>(totalSegs);
                const float taper = std::sin(std::min(1.0f, frac * 8.0f) * 0.5f * kPiF)
                                  * std::sin(std::min(1.0f, (1.0f - frac) * 8.0f) * 0.5f * kPiF);
                const float rad = sp.coilRadiusMm * taper;
                const float ang = 2.0f * kPiF * static_cast<float>(turns) * frac;
                const QVector3D pt = cStart + axis * (coilLen * frac)
                                   + (std::cos(ang) * u + std::sin(ang) * v) * rad;
                if (i > 0)
                    appendCylinderSolid(outSolidTris, prev, pt, wireRad, col, 7);
                prev = pt;
            }
            appendCylinderSolid(outSolidTris, prev, sp.endBWorld, wireRad, col, 8);
        }

        // 3. 外力 / 接触力 / 力矩三维矢量箭头
        for (const auto& fv : state.forceVectors)
        {
            if (fv.directionWorld.lengthSquared() <= 1.0e-8f || fv.lengthMm <= 1.0e-3f)
                continue;
            const QVector3D dir = fv.directionWorld.normalized();
            const uint32_t col  = packQColor(fv.color);
            const float shaftLen = fv.lengthMm * 0.72f;
            const QVector3D shaftEnd = fv.originWorld + dir * shaftLen;
            const QVector3D tip      = fv.originWorld + dir * fv.lengthMm;
            appendCylinderSolid(outSolidTris, fv.originWorld, shaftEnd, std::max(0.55f, fv.lengthMm * 0.036f), col, 10);
            appendConeSolid(outSolidTris, shaftEnd, tip, std::max(1.4f, fv.lengthMm * 0.095f), col, 12);
        }

        // 4. 运动体质心 / 测点三维空间轨迹曲线与当前时刻亮标
        for (const auto& tr : state.trajectories)
        {
            if (tr.points.size() < 2)
                continue;
            const uint32_t lineCol = packQColor(tr.color, 235);
            for (std::size_t i = 1; i < tr.points.size(); ++i)
                pushLine(outEdgeLines, tr.points[i - 1], tr.points[i], lineCol);

            if (tr.activePointIndex >= 0 && static_cast<std::size_t>(tr.activePointIndex) < tr.points.size())
            {
                appendOctaBeacon(outSolidTris, tr.points[static_cast<std::size_t>(tr.activePointIndex)],
                                 2.4f, packAbgr(255, 82, 118, 255));
            }
        }

        // 5. 柔性体峰值动应力热点三维菱形信标
        for (const auto& fb : state.deformedFlexBatches)
        {
            if (fb.hasHotspot)
            {
                appendOctaBeacon(outSolidTris, fb.hotspotWorldPos, 2.8f, packAbgr(255, 36, 92, 255));
            }
        }
    }

    QImage MxPostOverlayBuilder::renderLegendHudImage(const ContourLegendHudState& hud,
                                                      bool darkTheme,
                                                      int viewportHeightPx)
    {
        if (!hud.visible)
            return QImage();

        const double scale = std::clamp(static_cast<double>(viewportHeightPx) / 960.0, 0.90, 1.85);
        const int cardW = static_cast<int>(std::lround(236.0 * scale));
        const int cardH = static_cast<int>(std::lround(344.0 * scale));

        QImage img(cardW, cardH, QImage::Format_RGBA8888);
        img.fill(Qt::transparent);

        QPainter p(&img);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);

        const QColor bgCol     = darkTheme ? QColor(24, 31, 42, 214)  : QColor(250, 252, 255, 224);
        const QColor borderCol = darkTheme ? QColor(72, 88, 112, 190) : QColor(186, 202, 222, 210);
        const QColor titleCol  = darkTheme ? QColor(234, 240, 248)    : QColor(34, 44, 58);
        const QColor subCol    = darkTheme ? QColor(172, 188, 210)    : QColor(82, 96, 116);
        const QColor hotCol    = darkTheme ? QColor(255, 126, 138)    : QColor(204, 34, 52);

        const int pad = static_cast<int>(std::lround(11.0 * scale));
        const double rad = 7.0 * scale;
        QPainterPath cardPath;
        cardPath.addRoundedRect(QRectF(1.0, 1.0, cardW - 2.0, cardH - 2.0), rad, rad);
        p.fillPath(cardPath, bgCol);
        p.setPen(QPen(borderCol, std::max(1.0, 1.1 * scale)));
        p.drawPath(cardPath);

        QFont titleFont(QStringLiteral("Microsoft YaHei"));
        titleFont.setPixelSize(std::max(12, static_cast<int>(std::lround(13.0 * scale))));
        titleFont.setBold(true);

        QFont smallFont(QStringLiteral("Microsoft YaHei"));
        smallFont.setPixelSize(std::max(10, static_cast<int>(std::lround(11.0 * scale))));

        QFont tickFont(QStringLiteral("Consolas"));
        tickFont.setPixelSize(std::max(10, static_cast<int>(std::lround(11.0 * scale))));

        int curY = pad;
        p.setFont(titleFont);
        p.setPen(titleCol);
        const QString fullTitle = hud.unitText.isEmpty() || hud.unitText == QLatin1String("-")
            ? hud.quantityTitle
            : QStringLiteral("%1 (%2)").arg(hud.quantityTitle, hud.unitText);
        p.drawText(QRect(pad, curY, cardW - 2 * pad, static_cast<int>(std::lround(19.0 * scale))),
                   Qt::AlignLeft | Qt::AlignVCenter, fullTitle);
        curY += static_cast<int>(std::lround(21.0 * scale));

        if (!hud.timeStepBanner.isEmpty())
        {
            p.setFont(smallFont);
            p.setPen(subCol);
            p.drawText(QRect(pad, curY, cardW - 2 * pad, static_cast<int>(std::lround(16.0 * scale))),
                       Qt::AlignLeft | Qt::AlignVCenter, hud.timeStepBanner);
            curY += static_cast<int>(std::lround(18.0 * scale));
        }

        if (!hud.hotspotBanner.isEmpty())
        {
            p.setFont(smallFont);
            p.setPen(hotCol);
            p.drawText(QRect(pad, curY, cardW - 2 * pad, static_cast<int>(std::lround(16.0 * scale))),
                       Qt::AlignLeft | Qt::AlignVCenter, hud.hotspotBanner);
            curY += static_cast<int>(std::lround(20.0 * scale));
        }
        else
        {
            curY += static_cast<int>(std::lround(6.0 * scale));
        }

        const int barX = pad + static_cast<int>(std::lround(2.0 * scale));
        const int barW = static_cast<int>(std::lround(22.0 * scale));
        const int barTop = curY + static_cast<int>(std::lround(4.0 * scale));
        const int barBottom = cardH - pad - static_cast<int>(std::lround(8.0 * scale));
        const int barH = std::max(40, barBottom - barTop);

        const int bands = std::max(2, hud.bandCount);
        if (hud.discreteBands)
        {
            for (int b = 0; b < bands; ++b)
            {
                // 顶部为最大值 (t=1)，底部为最小值 (t=0)
                const double t = static_cast<double>(bands - 1 - b) / static_cast<double>(bands - 1);
                const int y0 = barTop + (b * barH) / bands;
                const int y1 = barTop + ((b + 1) * barH) / bands;
                p.fillRect(QRect(barX, y0, barW, std::max(1, y1 - y0)),
                           sampleContourColormap(t, hud.colormap, false, bands));
            }
        }
        else
        {
            for (int py = 0; py < barH; ++py)
            {
                const double t = 1.0 - static_cast<double>(py) / static_cast<double>(std::max(1, barH - 1));
                p.fillRect(QRect(barX, barTop + py, barW, 1),
                           sampleContourColormap(t, hud.colormap, false, bands));
            }
        }

        p.setPen(QPen(borderCol, 1.0));
        p.drawRect(QRect(barX, barTop, barW, barH));

        // 绘制 7 级等距刻度线与工程数值标签（Max .. Min）
        p.setFont(tickFont);
        const int tickCount = 7;
        const int textX = barX + barW + static_cast<int>(std::lround(9.0 * scale));
        const int textH = static_cast<int>(std::lround(15.0 * scale));
        for (int k = 0; k < tickCount; ++k)
        {
            const double fracFromTop = static_cast<double>(k) / static_cast<double>(tickCount - 1);
            const double val = static_cast<double>(hud.maxValue) * (1.0 - fracFromTop)
                             + static_cast<double>(hud.minValue) * fracFromTop;
            const int ty = barTop + static_cast<int>(std::lround(fracFromTop * barH));

            p.setPen(QPen(subCol, 1.0));
            p.drawLine(barX + barW, ty, barX + barW + static_cast<int>(std::lround(4.0 * scale)), ty);

            p.setPen(k == 0 ? hotCol : titleCol);
            QString lbl = formatEngineeringTick(val);
            if (k == 0)
                lbl += QStringLiteral(" (Max)");
            else if (k == tickCount - 1)
                lbl += QStringLiteral(" (Min)");

            p.drawText(QRect(textX, ty - textH / 2, cardW - textX - pad + 4, textH),
                       Qt::AlignLeft | Qt::AlignVCenter, lbl);
        }

        p.end();
        return img;
    }
}
