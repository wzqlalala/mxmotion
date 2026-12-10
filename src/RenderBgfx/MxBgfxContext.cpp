#include "MeshKernel/MxMeshEngine.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "RenderBgfx/MxTransformGizmo.h"
#include "Sketch/MxSketchDocument.h"

#include "UiPalette.h"

// 由 mx_shaderc 在构建期编译生成的 D3D11 SM5.0 内嵌字节码头文件
#include "vs_cad_solid.bin.h"
#include "vs_cad_instanced.bin.h"
#include "fs_cad_solid.bin.h"
#include "fs_oit_accum.bin.h"
#include "vs_fullscreen.bin.h"
#include "fs_oit_blit.bin.h"
#include "fs_sky_bg.bin.h"
#include "fs_hud_logo.bin.h"
#include "vs_cad_edge.bin.h"
#include "vs_cad_edge_instanced.bin.h"
#include "fs_cad_edge.bin.h"
#include "vs_pick_id.bin.h"
#include "vs_pick_id_instanced.bin.h"
#include "fs_pick_id.bin.h"

#include <QCoreApplication>
#include <QFileInfo>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace MxRender
{
    namespace
    {
        constexpr uint16_t kPickWindowSize = 17;
        constexpr int kPickHalfRadius = 8;
        constexpr uint16_t kInstanceStride = 80; // 5 x vec4 (64B worldMtx + 16B color/id)

        void computeCoordTriadMetrics(int vpW, int vpH, int& outX, int& outY, int& outSize)
        {
            outSize = std::clamp(static_cast<int>(std::lround(std::min(vpW, vpH) * 0.135)), 84, 240);
            const int margin = std::clamp(static_cast<int>(std::lround(std::min(vpW, vpH) * 0.016)), 10, 32);
            outX = margin;
            outY = vpH - outSize - margin;
        }

        MxCamera makeCoordTriadCamera(const MxCamera& mainCam)
        {
            MxCamera triadCam;
            triadCam.setTarget(QVector3D(0.18f, 0.18f, 0.18f));
            triadCam.setOrientation(mainCam.orientation());
            triadCam.setDistance(3.35f);
            return triadCam;
        }

        void appendSolidSphere(std::vector<MxGeo::RenderSolidVertex>& outTris,
                               const QVector3D& center,
                               float radius,
                               uint32_t abgr,
                               int latSegs = 12,
                               int lonSegs = 18)
        {
            constexpr float kPiF = 3.14159265359f;
            for (int i = 0; i < latSegs; ++i)
            {
                const float th0 = kPiF * (float(i) / float(latSegs) - 0.5f);
                const float th1 = kPiF * (float(i + 1) / float(latSegs) - 0.5f);
                const float c0 = std::cos(th0), s0 = std::sin(th0);
                const float c1 = std::cos(th1), s1 = std::sin(th1);

                for (int j = 0; j < lonSegs; ++j)
                {
                    const float ph0 = 2.0f * kPiF * (float(j) / float(lonSegs));
                    const float ph1 = 2.0f * kPiF * (float(j + 1) / float(lonSegs));

                    const QVector3D n00(c0 * std::cos(ph0), c0 * std::sin(ph0), s0);
                    const QVector3D n10(c0 * std::cos(ph1), c0 * std::sin(ph1), s0);
                    const QVector3D n11(c1 * std::cos(ph1), c1 * std::sin(ph1), s1);
                    const QVector3D n01(c1 * std::cos(ph0), c1 * std::sin(ph0), s1);

                    const QVector3D p00 = center + n00 * radius;
                    const QVector3D p10 = center + n10 * radius;
                    const QVector3D p11 = center + n11 * radius;
                    const QVector3D p01 = center + n01 * radius;

                    outTris.push_back({p00.x(), p00.y(), p00.z(), n00.x(), n00.y(), n00.z(), abgr, 0, 0});
                    outTris.push_back({p10.x(), p10.y(), p10.z(), n10.x(), n10.y(), n10.z(), abgr, 0, 0});
                    outTris.push_back({p11.x(), p11.y(), p11.z(), n11.x(), n11.y(), n11.z(), abgr, 0, 0});

                    outTris.push_back({p00.x(), p00.y(), p00.z(), n00.x(), n00.y(), n00.z(), abgr, 0, 0});
                    outTris.push_back({p11.x(), p11.y(), p11.z(), n11.x(), n11.y(), n11.z(), abgr, 0, 0});
                    outTris.push_back({p01.x(), p01.y(), p01.z(), n01.x(), n01.y(), n01.z(), abgr, 0, 0});
                }
            }
        }

        void appendSolidConeArrow(std::vector<MxGeo::RenderSolidVertex>& outTris,
                                  const QVector3D& baseOrigin,
                                  const QVector3D& axisDir,
                                  float stemLen,
                                  float stemRadius,
                                  float coneLen,
                                  float coneRadius,
                                  uint32_t abgr)
        {
            const QVector3D d = axisDir.normalized();
            const QVector3D ref = (std::abs(d.z()) < 0.85f) ? QVector3D(0, 0, 1) : QVector3D(1, 0, 0);
            const QVector3D u = QVector3D::crossProduct(ref, d).normalized();
            const QVector3D v = QVector3D::crossProduct(d, u).normalized();

            constexpr int kSegs = 18;
            constexpr float kTwoPi = 6.28318530718f;
            const QVector3D stemTop = baseOrigin + d * stemLen;
            const QVector3D tip     = stemTop + d * coneLen;

            for (int i = 0; i < kSegs; ++i)
            {
                const float a0 = (float(i) / float(kSegs)) * kTwoPi;
                const float a1 = (float(i + 1) / float(kSegs)) * kTwoPi;
                const QVector3D n0 = u * std::cos(a0) + v * std::sin(a0);
                const QVector3D n1 = u * std::cos(a1) + v * std::sin(a1);

                // 圆柱轴杆侧面
                const QVector3D b0 = baseOrigin + n0 * stemRadius;
                const QVector3D b1 = baseOrigin + n1 * stemRadius;
                const QVector3D t0 = stemTop + n0 * stemRadius;
                const QVector3D t1 = stemTop + n1 * stemRadius;
                outTris.push_back({b0.x(), b0.y(), b0.z(), n0.x(), n0.y(), n0.z(), abgr, 0, 0});
                outTris.push_back({b1.x(), b1.y(), b1.z(), n1.x(), n1.y(), n1.z(), abgr, 0, 0});
                outTris.push_back({t1.x(), t1.y(), t1.z(), n1.x(), n1.y(), n1.z(), abgr, 0, 0});
                outTris.push_back({b0.x(), b0.y(), b0.z(), n0.x(), n0.y(), n0.z(), abgr, 0, 0});
                outTris.push_back({t1.x(), t1.y(), t1.z(), n1.x(), n1.y(), n1.z(), abgr, 0, 0});
                outTris.push_back({t0.x(), t0.y(), t0.z(), n0.x(), n0.y(), n0.z(), abgr, 0, 0});

                // 圆锥箭头侧面
                const QVector3D c0 = stemTop + n0 * coneRadius;
                const QVector3D c1 = stemTop + n1 * coneRadius;
                const QVector3D cn0 = (n0 * coneLen + d * coneRadius).normalized();
                const QVector3D cn1 = (n1 * coneLen + d * coneRadius).normalized();
                const QVector3D cnTip = (cn0 + cn1).normalized();
                outTris.push_back({c0.x(),  c0.y(),  c0.z(),  cn0.x(),   cn0.y(),   cn0.z(),   abgr, 0, 0});
                outTris.push_back({c1.x(),  c1.y(),  c1.z(),  cn1.x(),   cn1.y(),   cn1.z(),   abgr, 0, 0});
                outTris.push_back({tip.x(), tip.y(), tip.z(), cnTip.x(), cnTip.y(), cnTip.z(), abgr, 0, 0});

                // 圆锥底盖
                const QVector3D bn = -d;
                outTris.push_back({stemTop.x(), stemTop.y(), stemTop.z(), bn.x(), bn.y(), bn.z(), abgr, 0, 0});
                outTris.push_back({c1.x(), c1.y(), c1.z(), bn.x(), bn.y(), bn.z(), abgr, 0, 0});
                outTris.push_back({c0.x(), c0.y(), c0.z(), bn.x(), bn.y(), bn.z(), abgr, 0, 0});
            }
        }

        struct ScreenQuadVertex
        {
            float x, y, z;
            float u, v;
        };

        uint32_t packAbgrColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
        {
            return (static_cast<uint32_t>(a) << 24)
                 | (static_cast<uint32_t>(b) << 16)
                 | (static_cast<uint32_t>(g) << 8)
                 | static_cast<uint32_t>(r);
        }

        template <std::size_t VSize, std::size_t FSize>
        bgfx::ProgramHandle createEmbeddedProgram(const uint8_t (&vsBytes)[VSize],
                                                  const uint8_t (&fsBytes)[FSize])
        {
            const bgfx::ShaderHandle vsh = bgfx::createShader(bgfx::makeRef(vsBytes, static_cast<uint32_t>(VSize)));
            const bgfx::ShaderHandle fsh = bgfx::createShader(bgfx::makeRef(fsBytes, static_cast<uint32_t>(FSize)));
            return bgfx::createProgram(vsh, fsh, true);
        }

        void submitFullscreenQuad(const bgfx::VertexLayout& layout)
        {
            if (bgfx::getAvailTransientVertexBuffer(6, layout) < 6)
                return;
            bgfx::TransientVertexBuffer tvb{};
            bgfx::allocTransientVertexBuffer(&tvb, 6, layout);
            auto* v = reinterpret_cast<ScreenQuadVertex*>(tvb.data);
            // D3D11 UV 原点在左上角：NDC (-1, +1) -> UV (0, 0), NDC (+1, -1) -> UV (1, 1)
            v[0] = {-1.0f,  1.0f, 0.0f, 0.0f, 0.0f};
            v[1] = { 1.0f,  1.0f, 0.0f, 1.0f, 0.0f};
            v[2] = { 1.0f, -1.0f, 0.0f, 1.0f, 1.0f};
            v[3] = {-1.0f,  1.0f, 0.0f, 0.0f, 0.0f};
            v[4] = { 1.0f, -1.0f, 0.0f, 1.0f, 1.0f};
            v[5] = {-1.0f, -1.0f, 0.0f, 0.0f, 1.0f};
            bgfx::setVertexBuffer(0, &tvb, 0, 6);
        }

        uint32_t unpackId24(const uint8_t rgba[4])
        {
            return static_cast<uint32_t>(rgba[0])
                 | (static_cast<uint32_t>(rgba[1]) << 8)
                 | (static_cast<uint32_t>(rgba[2]) << 16)
                 | (static_cast<uint32_t>(rgba[3]) << 24);
        }

        void appendLineSeg(std::vector<MxGeo::RenderEdgeVertex>& out,
                           const QVector3D& a,
                           const QVector3D& b,
                           uint32_t abgr,
                           float subId = 0.0f)
        {
            const float len = (b - a).length();
            out.push_back({a.x(), a.y(), a.z(), abgr, 0.0f, subId});
            out.push_back({b.x(), b.y(), b.z(), abgr, len,  subId});
        }

        void append3DCrossMarker(std::vector<MxGeo::RenderEdgeVertex>& out,
                                 const QVector3D& center,
                                 float halfSize,
                                 uint32_t abgr)
        {
            appendLineSeg(out, center - QVector3D(halfSize, 0, 0), center + QVector3D(halfSize, 0, 0), abgr);
            appendLineSeg(out, center - QVector3D(0, halfSize, 0), center + QVector3D(0, halfSize, 0), abgr);
            appendLineSeg(out, center - QVector3D(0, 0, halfSize), center + QVector3D(0, 0, halfSize), abgr);
        }

        void append3DCircleRing(std::vector<MxGeo::RenderEdgeVertex>& out,
                                const QVector3D& center,
                                const QVector3D& normalAxis,
                                float radius,
                                uint32_t abgr,
                                int segments = 32)
        {
            QVector3D n = normalAxis.normalized();
            if (n.lengthSquared() < 1e-6f)
                n = QVector3D(0, 0, 1);
            QVector3D ref = (std::abs(n.z()) < 0.85f) ? QVector3D(0, 0, 1) : QVector3D(1, 0, 0);
            const QVector3D u = QVector3D::crossProduct(ref, n).normalized();
            const QVector3D v = QVector3D::crossProduct(n, u).normalized();

            constexpr float kTwoPi = 6.28318530718f;
            QVector3D prev = center + u * radius;
            for (int i = 1; i <= segments; ++i)
            {
                const float ang = (static_cast<float>(i) / static_cast<float>(segments)) * kTwoPi;
                const QVector3D cur = center + (u * std::cos(ang) + v * std::sin(ang)) * radius;
                appendLineSeg(out, prev, cur, abgr);
                prev = cur;
            }
        }
    } // namespace

    MxBgfxContext& MxBgfxContext::instance()
    {
        static MxBgfxContext ctx;
        return ctx;
    }

    MxBgfxContext::MxBgfxContext(QObject* parent)
        : QObject(parent)
    {
        m_frameTimer.setSingleShot(true);
        m_frameTimer.setInterval(0);
        connect(&m_frameTimer, &QTimer::timeout, this, &MxBgfxContext::renderAllViewportsNow);
    }

    MxBgfxContext::~MxBgfxContext()
    {
        shutdown();
    }

    bool MxBgfxContext::initialize()
    {
        if (m_initialized)
            return true;

        bgfx::Init init;
        init.type = bgfx::RendererType::Direct3D11;
        init.swapChain.nwh = nullptr; // Headless 全局主设备（无主窗默认缓冲时宽高必须为 0x0），各视口按 HWND 独立挂载 SwapChain
        init.swapChain.width = 0;
        init.swapChain.height = 0;
        init.swapChain.formatColor = bgfx::TextureFormat::BGRA8;
        init.swapChain.formatDepthStencil = bgfx::TextureFormat::D24S8;
        init.limits.minTransientVbSize = 24 * 1024 * 1024;
        init.limits.minTransientIbSize = 6 * 1024 * 1024;

        if (!bgfx::init(init))
            return false;

        m_homogeneousDepth = bgfx::getCaps()->homogeneousDepth;

        // OIT MRT 清除色板：槽位 0 = (0,0,0,0) 用于 accum，槽位 1 = (1,1,1,1) 用于 reveal
        bgfx::setPaletteColor(0, 0.0f, 0.0f, 0.0f, 0.0f);
        bgfx::setPaletteColor(1, 1.0f, 1.0f, 1.0f, 1.0f);

        // 顶点布局 1：与 MxGeo::RenderSolidVertex 内存字节严格对齐 (36 bytes)
        m_solidLayout.begin()
            .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Color0,    4, bgfx::AttribType::Uint8, true)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .end();

        // 顶点布局 2：与 MxGeo::RenderEdgeVertex 内存字节严格对齐 (24 bytes)
        m_edgeLayout.begin()
            .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Color0,    4, bgfx::AttribType::Uint8, true)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .end();

        // 顶点布局 3：全屏背景与 OIT 合成矩形 (20 bytes)
        m_screenQuadLayout.begin()
            .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .end();

        // 加载全部 D3D11 SM5.0 着色器程序
        m_progSolid          = createEmbeddedProgram(g_vs_cad_solid,          g_fs_cad_solid);
        m_progSolidInstanced = createEmbeddedProgram(g_vs_cad_instanced,      g_fs_cad_solid);
        m_progOitAccumInst   = createEmbeddedProgram(g_vs_cad_instanced,      g_fs_oit_accum);
        m_progOitBlit        = createEmbeddedProgram(g_vs_fullscreen,         g_fs_oit_blit);
        m_progSkyBg          = createEmbeddedProgram(g_vs_fullscreen,         g_fs_sky_bg);
        m_progHudLogo        = createEmbeddedProgram(g_vs_fullscreen,         g_fs_hud_logo);
        m_progEdge           = createEmbeddedProgram(g_vs_cad_edge,           g_fs_cad_edge);
        m_progEdgeInstanced  = createEmbeddedProgram(g_vs_cad_edge_instanced, g_fs_cad_edge);
        m_progPick           = createEmbeddedProgram(g_vs_pick_id,            g_fs_pick_id);
        m_progPickInstanced  = createEmbeddedProgram(g_vs_pick_id_instanced,  g_fs_pick_id);

        // 创建 Uniform 句柄
        m_uBaseColor      = bgfx::createUniform("u_baseColor",      bgfx::UniformType::Vec4);
        m_uCameraAndFlags = bgfx::createUniform("u_cameraAndFlags", bgfx::UniformType::Vec4);
        m_uSectionPlane   = bgfx::createUniform("u_sectionPlane",   bgfx::UniformType::Vec4);
        m_uSectionStyle   = bgfx::createUniform("u_sectionStyle",   bgfx::UniformType::Vec4);
        m_uHighlightColor = bgfx::createUniform("u_highlightColor", bgfx::UniformType::Vec4);
        m_uSkyTopColor    = bgfx::createUniform("u_skyTopColor",    bgfx::UniformType::Vec4);
        m_uSkyBottomColor = bgfx::createUniform("u_skyBottomColor", bgfx::UniformType::Vec4);
        m_uEdgeParams     = bgfx::createUniform("u_edgeParams",     bgfx::UniformType::Vec4);
        m_uPickEntity     = bgfx::createUniform("u_pickEntity",     bgfx::UniformType::Vec4);
        m_sOitAccum       = bgfx::createUniform("s_oitAccum",       bgfx::UniformType::Sampler);
        m_sOitReveal      = bgfx::createUniform("s_oitReveal",      bgfx::UniformType::Sampler);
        m_sLogoTex        = bgfx::createUniform("s_logoTex",        bgfx::UniformType::Sampler);
        m_uLogoParams     = bgfx::createUniform("u_logoParams",     bgfx::UniformType::Vec4);

        // 预建 17x17 局部拾取 CPU 回读暂存纹理
        const uint64_t rbFlags = BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK;
        m_pickReadback0 = bgfx::createTexture2D(kPickWindowSize, kPickWindowSize, false, 1, bgfx::TextureFormat::RGBA8, rbFlags);
        m_pickReadback1 = bgfx::createTexture2D(kPickWindowSize, kPickWindowSize, false, 1, bgfx::TextureFormat::RGBA8, rbFlags);

        m_initialized = true;
        return true;
    }

    void MxBgfxContext::shutdown()
    {
        if (!m_initialized)
            return;

        m_frameTimer.stop();
        for (MxBgfxViewport* vp : m_viewports)
        {
            if (vp)
                vp->releaseGpuResources();
        }
        m_viewports.clear();

        clearProtoGpuCache();
        destroyPickTargets();

        auto safeDestroyTex = [](bgfx::TextureHandle& h) {
            if (bgfx::isValid(h)) { bgfx::destroy(h); h = BGFX_INVALID_HANDLE; }
        };
        safeDestroyTex(m_pickReadback0);
        safeDestroyTex(m_pickReadback1);
        safeDestroyTex(m_brandLogoTex);

        auto safeDestroyProg = [](bgfx::ProgramHandle& h) {
            if (bgfx::isValid(h)) { bgfx::destroy(h); h = BGFX_INVALID_HANDLE; }
        };
        safeDestroyProg(m_progSolid);
        safeDestroyProg(m_progSolidInstanced);
        safeDestroyProg(m_progOitAccumInst);
        safeDestroyProg(m_progOitBlit);
        safeDestroyProg(m_progSkyBg);
        safeDestroyProg(m_progHudLogo);
        safeDestroyProg(m_progEdge);
        safeDestroyProg(m_progEdgeInstanced);
        safeDestroyProg(m_progPick);
        safeDestroyProg(m_progPickInstanced);

        auto safeDestroyUni = [](bgfx::UniformHandle& h) {
            if (bgfx::isValid(h)) { bgfx::destroy(h); h = BGFX_INVALID_HANDLE; }
        };
        safeDestroyUni(m_uBaseColor);
        safeDestroyUni(m_uCameraAndFlags);
        safeDestroyUni(m_uSectionPlane);
        safeDestroyUni(m_uSectionStyle);
        safeDestroyUni(m_uHighlightColor);
        safeDestroyUni(m_uSkyTopColor);
        safeDestroyUni(m_uSkyBottomColor);
        safeDestroyUni(m_uEdgeParams);
        safeDestroyUni(m_uPickEntity);
        safeDestroyUni(m_sOitAccum);
        safeDestroyUni(m_sOitReveal);
        safeDestroyUni(m_sLogoTex);
        safeDestroyUni(m_uLogoParams);
        if (bgfx::isValid(m_hudLegendTex))
        {
            bgfx::destroy(m_hudLegendTex);
            m_hudLegendTex = BGFX_INVALID_HANDLE;
        }
        m_hudLegendHash = 0;

        bgfx::shutdown();
        m_initialized = false;
    }

    bgfx::RendererType::Enum MxBgfxContext::rendererType() const
    {
        return m_initialized ? bgfx::getRendererType() : bgfx::RendererType::Noop;
    }

    QString MxBgfxContext::rendererName() const
    {
        if (!m_initialized)
            return QStringLiteral("Uninitialized");
        return QString::fromUtf8(bgfx::getRendererName(bgfx::getRendererType()));
    }

    void MxBgfxContext::registerViewport(MxBgfxViewport* vp)
    {
        if (!vp)
            return;
        if (std::find(m_viewports.begin(), m_viewports.end(), vp) == m_viewports.end())
            m_viewports.push_back(vp);
    }

    void MxBgfxContext::unregisterViewport(MxBgfxViewport* vp)
    {
        m_viewports.erase(std::remove(m_viewports.begin(), m_viewports.end(), vp), m_viewports.end());
    }

    void MxBgfxContext::requestFrame()
    {
        if (!m_initialized || m_renderingFrame)
            return;
        if (!m_frameTimer.isActive())
            m_frameTimer.start();
    }

    void MxBgfxContext::renderAllViewportsNow()
    {
        if (!m_initialized || m_renderingFrame)
            return;
        m_renderingFrame = true;

        bgfx::ViewId nextBaseView = 0;
        bool anySubmitted = false;
        for (MxBgfxViewport* vp : m_viewports)
        {
            if (!vp || !vp->isVisible() || vp->width() < 4 || vp->height() < 4)
                continue;
            if (vp->prepareAndSubmit(nextBaseView))
            {
                nextBaseView = static_cast<bgfx::ViewId>(nextBaseView + 8);
                anySubmitted = true;
            }
        }

        if (anySubmitted)
        {
            bgfx::frame();
            if (const bgfx::Stats* st = bgfx::getStats())
                m_lastDrawCalls = st->numDraw;
        }
        m_renderingFrame = false;
    }

    void MxBgfxContext::ensureBrandLogoTexture()
    {
        if (!m_initialized || bgfx::isValid(m_brandLogoTex))
            return;

        QImage img(QStringLiteral(":/mMainWidgets/Icon/mxsim_viewport_logo.png"));
        if (img.isNull())
        {
            const QString fallback = QCoreApplication::applicationDirPath() + QStringLiteral("/../../GUI/resource/Icon/mxsim_viewport_logo.png");
            if (QFileInfo::exists(fallback))
                img.load(fallback);
        }
        if (img.isNull())
            return;

        QImage rgba = img.convertToFormat(QImage::Format_RGBA8888);
        m_brandLogoWidth  = rgba.width();
        m_brandLogoHeight = rgba.height();
        const uint32_t byteSize = static_cast<uint32_t>(rgba.width() * rgba.height() * 4);
        const bgfx::Memory* mem = bgfx::alloc(byteSize);
        for (int y = 0; y < rgba.height(); ++y)
        {
            std::memcpy(mem->data + static_cast<std::size_t>(y * rgba.width() * 4),
                        rgba.constScanLine(y),
                        static_cast<std::size_t>(rgba.width() * 4));
        }
        m_brandLogoTex = bgfx::createTexture2D(
            static_cast<uint16_t>(rgba.width()),
            static_cast<uint16_t>(rgba.height()),
            false, 1,
            bgfx::TextureFormat::RGBA8,
            BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP,
            mem);
    }

    void MxBgfxContext::syncHudLegendTexture(const ContourLegendHudState& hud, bool darkTheme, int vpHeight)
    {
        if (!m_initialized || !hud.visible)
            return;

        const uint64_t nextHash = hud.contentHash(darkTheme, vpHeight);
        if (bgfx::isValid(m_hudLegendTex) && m_hudLegendHash == nextHash)
            return;

        QImage rgba = MxPostOverlayBuilder::renderLegendHudImage(hud, darkTheme, vpHeight);
        if (rgba.isNull())
            return;
        if (rgba.format() != QImage::Format_RGBA8888)
            rgba = rgba.convertToFormat(QImage::Format_RGBA8888);

        if (bgfx::isValid(m_hudLegendTex))
        {
            bgfx::destroy(m_hudLegendTex);
            m_hudLegendTex = BGFX_INVALID_HANDLE;
        }

        m_hudLegendWidth  = rgba.width();
        m_hudLegendHeight = rgba.height();
        m_hudLegendHash   = nextHash;

        const uint32_t byteSize = static_cast<uint32_t>(rgba.width() * rgba.height() * 4);
        const bgfx::Memory* mem = bgfx::alloc(byteSize);
        for (int y = 0; y < rgba.height(); ++y)
        {
            std::memcpy(mem->data + static_cast<std::size_t>(y * rgba.width() * 4),
                        rgba.constScanLine(y),
                        static_cast<std::size_t>(rgba.width() * 4));
        }
        m_hudLegendTex = bgfx::createTexture2D(
            static_cast<uint16_t>(rgba.width()),
            static_cast<uint16_t>(rgba.height()),
            false, 1,
            bgfx::TextureFormat::RGBA8,
            BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP,
            mem);
    }

    void MxBgfxContext::clearProtoGpuCache()
    {
        for (auto& kv : m_protoCache)
        {
            if (bgfx::isValid(kv.second.solidVb)) bgfx::destroy(kv.second.solidVb);
            if (bgfx::isValid(kv.second.solidIb)) bgfx::destroy(kv.second.solidIb);
            if (bgfx::isValid(kv.second.edgeVb))  bgfx::destroy(kv.second.edgeVb);
            if (bgfx::isValid(kv.second.edgeIb))  bgfx::destroy(kv.second.edgeIb);
        }
        m_protoCache.clear();
        m_cachedDocRevision = 0;
        m_cachedDocPtr = nullptr;
    }

    void MxBgfxContext::syncDocumentGpuCache(const MxGeo::MxAssemblyDocument& doc)
    {
        if (!m_initialized)
            return;
        if (m_cachedDocPtr == &doc && m_cachedDocRevision == doc.revision())
            return;

        clearProtoGpuCache();
        m_cachedDocPtr = &doc;
        m_cachedDocRevision = doc.revision();

        for (const MxGeo::PartPrototype& proto : doc.prototypes())
        {
            ProtoGpuCache gpu;
            if (!proto.triVertices.empty() && !proto.triIndices.empty())
            {
                const bgfx::Memory* vMem = bgfx::copy(
                    proto.triVertices.data(),
                    static_cast<uint32_t>(proto.triVertices.size() * sizeof(MxGeo::RenderSolidVertex)));
                const bgfx::Memory* iMem = bgfx::copy(
                    proto.triIndices.data(),
                    static_cast<uint32_t>(proto.triIndices.size() * sizeof(uint32_t)));
                gpu.solidVb = bgfx::createVertexBuffer(vMem, m_solidLayout);
                gpu.solidIb = bgfx::createIndexBuffer(iMem, BGFX_BUFFER_INDEX32);
                gpu.numSolidVertices = static_cast<uint32_t>(proto.triVertices.size());
                gpu.numSolidIndices  = static_cast<uint32_t>(proto.triIndices.size());

                gpu.faceRanges.resize(static_cast<std::size_t>(proto.faceMap.Extent() + 1));
                for (std::size_t ti = 0; ti < proto.triFaceIds.size(); ++ti)
                {
                    const uint32_t fid = proto.triFaceIds[ti];
                    if (fid < gpu.faceRanges.size())
                    {
                        SubRange& r = gpu.faceRanges[fid];
                        const uint32_t idx0 = static_cast<uint32_t>(ti * 3);
                        if (r.numIndices == 0)
                            r.firstIndex = idx0;
                        r.numIndices += 3;
                    }
                }
            }

            if (!proto.edgeVertices.empty() && !proto.edgeIndices.empty())
            {
                const bgfx::Memory* evMem = bgfx::copy(
                    proto.edgeVertices.data(),
                    static_cast<uint32_t>(proto.edgeVertices.size() * sizeof(MxGeo::RenderEdgeVertex)));
                const bgfx::Memory* eiMem = bgfx::copy(
                    proto.edgeIndices.data(),
                    static_cast<uint32_t>(proto.edgeIndices.size() * sizeof(uint32_t)));
                gpu.edgeVb = bgfx::createVertexBuffer(evMem, m_edgeLayout);
                gpu.edgeIb = bgfx::createIndexBuffer(eiMem, BGFX_BUFFER_INDEX32);
                gpu.numEdgeVertices = static_cast<uint32_t>(proto.edgeVertices.size());
                gpu.numEdgeIndices  = static_cast<uint32_t>(proto.edgeIndices.size());

                gpu.edgeRanges.resize(static_cast<std::size_t>(proto.edgeMap.Extent() + 1));
                for (std::size_t si = 0; si < proto.segEdgeIds.size(); ++si)
                {
                    const uint32_t eid = proto.segEdgeIds[si];
                    if (eid < gpu.edgeRanges.size())
                    {
                        SubRange& r = gpu.edgeRanges[eid];
                        const uint32_t idx0 = static_cast<uint32_t>(si * 2);
                        if (r.numIndices == 0)
                            r.firstIndex = idx0;
                        r.numIndices += 2;
                    }
                }
            }

            m_protoCache.emplace(proto.protoId, std::move(gpu));
        }
    }

    void MxBgfxContext::submitViewportPasses(bgfx::ViewId baseViewId,
                                             const ViewportTargets& targets,
                                             const MxGeo::MxAssemblyDocument& doc,
                                             const MxCamera& camera,
                                             const ViewportRenderSettings& settings,
                                             const SceneSelectionState& selection)
    {
        if (!m_initialized || !bgfx::isValid(targets.targetFb) || targets.width < 2 || targets.height < 2)
            return;

        syncDocumentGpuCache(doc);

        const uint16_t vpW = static_cast<uint16_t>(targets.width);
        const uint16_t vpH = static_cast<uint16_t>(targets.height);
        const QMatrix4x4 viewMtx = camera.viewMatrix();
        const QMatrix4x4 projMtx = camera.projectionMatrix(targets.width, targets.height, m_homogeneousDepth);
        const QVector3D eyePos = camera.eyePosition();

        const bgfx::ViewId vOpaque   = baseViewId;
        const bgfx::ViewId vEdges    = static_cast<bgfx::ViewId>(baseViewId + 1);
        const bgfx::ViewId vOitAccum = static_cast<bgfx::ViewId>(baseViewId + 2);
        const bgfx::ViewId vOitComp  = static_cast<bgfx::ViewId>(baseViewId + 3);
        const bgfx::ViewId vGizmo     = static_cast<bgfx::ViewId>(baseViewId + 4);
        const bgfx::ViewId vViewCube  = static_cast<bgfx::ViewId>(baseViewId + 5);
        const bgfx::ViewId vTriad     = static_cast<bgfx::ViewId>(baseViewId + 6);
        const bgfx::ViewId vHudLegend = static_cast<bgfx::ViewId>(baseViewId + 7);

        // 1. 按当前 UiPalette 主题设定视口渐变天空色（1:1 还原 MxSim 清爽工程冰蓝渐变背景）
        float skyTop[4]    = {0.812f, 0.878f, 0.945f, 1.0f}; // #CFE0F1
        float skyBottom[4] = {0.933f, 0.957f, 0.982f, 1.0f}; // #EEF4FA
        uint32_t edgeLineRgb[3] = {36, 50, 68};
        float edgeAlpha = 0.54f;
        const auto curTheme = MxFunctions::UiPalette::theme();
        if (curTheme == MxFunctions::UiPalette::Theme::Dark)
        {
            skyTop[0] = 0.094f; skyTop[1] = 0.129f; skyTop[2] = 0.176f;
            skyBottom[0] = 0.145f; skyBottom[1] = 0.192f; skyBottom[2] = 0.255f;
            edgeLineRgb[0] = 15; edgeLineRgb[1] = 23; edgeLineRgb[2] = 38;
            edgeAlpha = 0.64f;
        }
        else if (curTheme == MxFunctions::UiPalette::Theme::EyeCare)
        {
            skyTop[0] = 0.816f; skyTop[1] = 0.894f; skyTop[2] = 0.804f;
            skyBottom[0] = 0.925f; skyBottom[1] = 0.961f; skyBottom[2] = 0.918f;
            edgeLineRgb[0] = 42; edgeLineRgb[1] = 62; edgeLineRgb[2] = 48;
            edgeAlpha = 0.52f;
        }

        // 剖切平面参数
        const QVector3D secN = settings.sectionNormal.normalized();
        const float sectionPlaneVec[4] = {secN.x(), secN.y(), secN.z(), -settings.sectionOffset};
        const float sectionOn = settings.sectionEnabled ? 1.0f : 0.0f;

        // 按享元 protoId 聚合不透明与 OIT 半透明实例批次（GPU Hardware Instancing）
        struct InstanceEntry
        {
            uint32_t nodeId;
            QMatrix4x4 worldMtx;
            QColor color;
            bool hasColorOverride;
            float alpha;
        };
        std::unordered_map<uint32_t, std::vector<InstanceEntry>> opaqueBatches;
        std::unordered_map<uint32_t, std::vector<InstanceEntry>> transBatches;
        std::vector<MxGeo::RenderSolidVertex> femSolidTris;
        std::vector<MxGeo::RenderEdgeVertex>  femWireLines;

        auto resolveNodeWorldMatrix = [&](uint32_t nodeId) -> QMatrix4x4 {
            if (selection.postState && selection.postState->postAnimationActive)
            {
                auto it = selection.postState->postNodeWorldMatrices.find(nodeId);
                if (it != selection.postState->postNodeWorldMatrices.end())
                    return it->second;
            }
            return doc.effectiveWorldMatrix(nodeId, settings.explosionFactor);
        };

        for (const MxGeo::AssemblyNode& n : doc.nodes())
        {
            if (n.isSubAssembly || n.protoId == 0 || !doc.isNodeEffectivelyVisible(n.nodeId))
                continue;
            if (selection.postState && selection.postState->hiddenRigidNodeIds.count(n.nodeId))
                continue;

            const QMatrix4x4 worldMtx = resolveNodeWorldMatrix(n.nodeId);
            const QColor effColor     = doc.effectiveNodeColor(n.nodeId);

            // 若该享元原型已生成有限元网格且开启网格显示：走自研 CAE 网格渲染通道（支持质量云图与 3D 四面体锯齿整单元剖切！）
            if (settings.showFiniteElementMesh && selection.prototypeMeshes)
            {
                auto itMesh = selection.prototypeMeshes->find(n.protoId);
                if (itMesh != selection.prototypeMeshes->end() && !itMesh->second.isEmpty())
                {
                    MxMesh::MxMeshEngine::buildViewportMeshPrimitives(
                        itMesh->second,
                        worldMtx,
                        effColor,
                        settings.meshQualityColorMode,
                        settings.sectionEnabled,
                        secN,
                        settings.sectionOffset,
                        femSolidTris,
                        femWireLines);
                    continue;
                }
            }

            InstanceEntry entry;
            entry.nodeId   = n.nodeId;
            entry.worldMtx = worldMtx;
            entry.color    = effColor;
            entry.hasColorOverride = n.colorOverride.has_value();
            entry.alpha    = std::clamp(1.0f - static_cast<float>(n.transparencyPercent) / 100.0f, 0.08f, 1.0f);

            if (n.transparencyPercent > 0 && bgfx::isValid(targets.oitFb))
                transBatches[n.protoId].push_back(entry);
            else
                opaqueBatches[n.protoId].push_back(entry);
        }

        // 前后处理大一统叠加：柔性体动态变形云图网格 + 三维多体运动副/伸缩螺旋弹簧/载荷矢量/空间轨迹线
        if (selection.postState)
        {
            for (const auto& fb : selection.postState->deformedFlexBatches)
            {
                femSolidTris.insert(femSolidTris.end(), fb.solidTris.begin(), fb.solidTris.end());
                if (selection.postState->showDeformedWireframe)
                    femWireLines.insert(femWireLines.end(), fb.wireLines.begin(), fb.wireLines.end());
            }
            MxPostOverlayBuilder::buildMultibodySymbolPrimitives(
                *selection.postState, femSolidTris, femWireLines);
        }

        auto fillInstanceBuffer = [](const std::vector<InstanceEntry>& list, bgfx::InstanceDataBuffer& outIdb) -> uint32_t {
            const uint32_t avail = bgfx::getAvailInstanceDataBuffer(static_cast<uint32_t>(list.size()), kInstanceStride);
            if (avail == 0)
                return 0;
            bgfx::allocInstanceDataBuffer(&outIdb, avail, kInstanceStride);
            for (uint32_t i = 0; i < avail; ++i)
            {
                float* dst = reinterpret_cast<float*>(outIdb.data + i * kInstanceStride);
                std::memcpy(dst, list[i].worldMtx.constData(), 16 * sizeof(float));
                dst[16] = static_cast<float>(list[i].color.redF());
                dst[17] = static_cast<float>(list[i].color.greenF());
                dst[18] = static_cast<float>(list[i].color.blueF());
                // 若无实例覆盖色，用负号通知顶点着色器保留原型多色表面顶点色
                dst[19] = list[i].hasColorOverride ? list[i].alpha : -list[i].alpha;
            }
            return avail;
        };

        // 锁定全部 CAD 多阶段视图为严格顺序执行（防止默认按 ProgramHandle 排序导致全屏天空覆盖实体着色！）
        bgfx::setViewMode(vOpaque,   bgfx::ViewMode::Sequential);
        bgfx::setViewMode(vEdges,    bgfx::ViewMode::Sequential);
        bgfx::setViewMode(vOitAccum, bgfx::ViewMode::Sequential);
        bgfx::setViewMode(vOitComp,  bgfx::ViewMode::Sequential);
        bgfx::setViewMode(vGizmo,    bgfx::ViewMode::Sequential);
        bgfx::setViewMode(vViewCube,  bgfx::ViewMode::Sequential);
        bgfx::setViewMode(vTriad,     bgfx::ViewMode::Sequential);
        bgfx::setViewMode(vHudLegend, bgfx::ViewMode::Sequential);

        // ================= View 0: 天空背景 + 基准网格 + 不透明实体与剖切封盖面 =================
        bgfx::setViewFrameBuffer(vOpaque, targets.targetFb);
        bgfx::setViewRect(vOpaque, 0, 0, vpW, vpH);
        bgfx::setViewClear(vOpaque, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH | BGFX_CLEAR_STENCIL, 0xdce4f0ff, 1.0f, 0);
        bgfx::setViewTransform(vOpaque, viewMtx.constData(), projMtx.constData());
        bgfx::touch(vOpaque);

        // 0.1 全屏渐变天空
        submitFullscreenQuad(m_screenQuadLayout);
        bgfx::setUniform(m_uSkyTopColor, skyTop);
        bgfx::setUniform(m_uSkyBottomColor, skyBottom);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        bgfx::submit(vOpaque, m_progSkyBg);

        // 0.2 地面参考网格与世界坐标原点轴标
        if (settings.showGroundGrid)
        {
            std::vector<MxGeo::RenderEdgeVertex> gridVerts;
            gridVerts.reserve(240);
            const MxGeo::BBox3D bounds = doc.computeSceneWorldBounds(0.0f);
            const float gridZ = bounds.isValid() ? (bounds.minPt.z() - 2.0f) : -30.0f;
            const float halfExt = 160.0f;
            const float step = 20.0f;
            const uint32_t minorCol = (curTheme == MxFunctions::UiPalette::Theme::Dark)
                ? packAbgrColor(58, 70, 88, 120)
                : packAbgrColor(186, 198, 214, 145);
            const uint32_t majorCol = (curTheme == MxFunctions::UiPalette::Theme::Dark)
                ? packAbgrColor(88, 105, 130, 175)
                : packAbgrColor(142, 158, 180, 190);

            for (int i = -8; i <= 8; ++i)
            {
                const float c = static_cast<float>(i) * step;
                const uint32_t col = (i % 4 == 0) ? majorCol : minorCol;
                if (i != 0)
                {
                    appendLineSeg(gridVerts, QVector3D(c, -halfExt, gridZ), QVector3D(c, halfExt, gridZ), col);
                    appendLineSeg(gridVerts, QVector3D(-halfExt, c, gridZ), QVector3D(halfExt, c, gridZ), col);
                }
            }
            // 原点 X(红)/Y(绿)/Z(蓝) 基准轴
            appendLineSeg(gridVerts, QVector3D(-halfExt, 0, gridZ), QVector3D(halfExt, 0, gridZ), packAbgrColor(220, 68, 68, 210));
            appendLineSeg(gridVerts, QVector3D(0, -halfExt, gridZ), QVector3D(0, halfExt, gridZ), packAbgrColor(46, 178, 96, 210));
            appendLineSeg(gridVerts, QVector3D(0, 0, gridZ),        QVector3D(0, 0, gridZ + 45.0f), packAbgrColor(45, 128, 232, 220));

            const uint32_t nGrid = static_cast<uint32_t>(gridVerts.size());
            if (bgfx::getAvailTransientVertexBuffer(nGrid, m_edgeLayout) >= nGrid)
            {
                bgfx::TransientVertexBuffer tvb{};
                bgfx::allocTransientVertexBuffer(&tvb, nGrid, m_edgeLayout);
                std::memcpy(tvb.data, gridVerts.data(), nGrid * sizeof(MxGeo::RenderEdgeVertex));

                QMatrix4x4 ident;
                bgfx::setTransform(ident.constData());
                bgfx::setVertexBuffer(0, &tvb, 0, nGrid);
                const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
                const float edgeP[4] = {0.0f, 0.0f, 1.0f, 0.0f};
                const float noSec[4] = {0.0f, 0.45f, 0.0f, 0.35f};
                bgfx::setUniform(m_uBaseColor, white);
                bgfx::setUniform(m_uEdgeParams, edgeP);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, noSec);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_DEPTH_TEST_LEQUAL
                             | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA);
                bgfx::submit(vOpaque, m_progEdge);
            }
        }

        // 0.3 不透明享元硬件实例化三角面绘制（非纯线框模式）
        const bool drawSolidFaces = (settings.displayMode != DisplayMode::Wireframe);
        if (drawSolidFaces)
        {
            for (const auto& kv : opaqueBatches)
            {
                auto itGpu = m_protoCache.find(kv.first);
                if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.solidVb))
                    continue;
                const ProtoGpuCache& gpu = itGpu->second;

                bgfx::InstanceDataBuffer idb{};
                const uint32_t instCount = fillInstanceBuffer(kv.second, idb);
                if (instCount == 0)
                    continue;

                const float camFlags[4] = {eyePos.x(), eyePos.y(), eyePos.z(),
                                           (settings.displayMode == DisplayMode::HiddenLineDash) ? 1.0f : 0.0f};
                const float secStyle[4] = {sectionOn, 0.42f,
                                           (settings.displayMode == DisplayMode::HiddenLineDash) ? 0.92f : 0.0f,
                                           0.38f};
                const float hlrPaper[4] = {0.96f, 0.97f, 0.99f, 1.0f};

                bgfx::setVertexBuffer(0, gpu.solidVb);
                bgfx::setIndexBuffer(gpu.solidIb);
                bgfx::setInstanceDataBuffer(&idb, 0, instCount);
                bgfx::setUniform(m_uCameraAndFlags, camFlags);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, secStyle);
                bgfx::setUniform(m_uHighlightColor, hlrPaper);
                // 双面受光不剔除，保证壳体内腔与薄壁完整显示
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                             | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA);
                bgfx::submit(vOpaque, m_progSolidInstanced);

                // 0.4 若启用实时剖切：利用背面绘制 45° 机械工程斜线剖面阴影封盖层
                if (settings.sectionEnabled && settings.displayMode != DisplayMode::HiddenLineDash)
                {
                    bgfx::InstanceDataBuffer capIdb{};
                    const uint32_t capCount = fillInstanceBuffer(kv.second, capIdb);
                    if (capCount > 0)
                    {
                        const float capCamFlags[4] = {eyePos.x(), eyePos.y(), eyePos.z(), 2.0f}; // mode=2: 45° cross-hatch cap
                        const float capStyle[4]    = {1.0f, 0.48f, 0.0f, 0.35f};
                        const float zeroHl[4]      = {1.0f, 0.6f, 0.2f, 1.0f};

                        bgfx::setVertexBuffer(0, gpu.solidVb);
                        bgfx::setIndexBuffer(gpu.solidIb);
                        bgfx::setInstanceDataBuffer(&capIdb, 0, capCount);
                        bgfx::setUniform(m_uCameraAndFlags, capCamFlags);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, capStyle);
                        bgfx::setUniform(m_uHighlightColor, zeroHl);
                        // OCCT 正向外表面为逆时针 CCW，剔除正面 (CULL_CCW) 仅保留朝向剖切面的实体内壁做斜线填充
                        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                                     | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_CULL_CCW | BGFX_STATE_MSAA);
                        bgfx::submit(vOpaque, m_progSolidInstanced);
                    }
                }
            }

            // 0.5 精确 B-Rep 子曲面级悬停与多选高亮覆盖（零顶点复制，仅提交对应 faceId 的索引区间！）
            auto drawFaceHighlight = [&](const MxGeo::SmartPickHit& hit, const float hlCol[4], float mixRatio) {
                if (!hit.isValid())
                    return;
                if (hit.topoKind != MxGeo::TopoKind::Face && hit.topoKind != MxGeo::TopoKind::Part && hit.topoKind != MxGeo::TopoKind::Solid)
                    return;
                const MxGeo::AssemblyNode* n = doc.node(hit.instanceNodeId);
                if (!n || n->isSubAssembly || !doc.isNodeEffectivelyVisible(n->nodeId))
                    return;
                if (n->transparencyPercent > 0 && bgfx::isValid(targets.oitFb))
                    return;
                auto itGpu = m_protoCache.find(n->protoId);
                if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.solidVb))
                    return;
                const ProtoGpuCache& gpu = itGpu->second;

                uint32_t firstIdx = 0;
                uint32_t numIdx   = gpu.numSolidIndices;
                if (hit.topoKind == MxGeo::TopoKind::Face)
                {
                    if (hit.subShapeIndex == 0 || hit.subShapeIndex >= gpu.faceRanges.size())
                        return;
                    firstIdx = gpu.faceRanges[hit.subShapeIndex].firstIndex;
                    numIdx   = gpu.faceRanges[hit.subShapeIndex].numIndices;
                    if (numIdx == 0)
                        return;
                }

                const QMatrix4x4 worldMtx = resolveNodeWorldMatrix(n->nodeId);
                const float baseWhite[4] = {1.0f, 1.0f, 1.0f, 0.88f};
                const float camFlags[4]  = {eyePos.x(), eyePos.y(), eyePos.z(), 0.0f};
                const float secStyle[4]  = {sectionOn, 0.42f, mixRatio, 0.55f};

                bgfx::setTransform(worldMtx.constData());
                bgfx::setVertexBuffer(0, gpu.solidVb);
                bgfx::setIndexBuffer(gpu.solidIb, firstIdx, numIdx);
                bgfx::setUniform(m_uBaseColor, baseWhite);
                bgfx::setUniform(m_uCameraAndFlags, camFlags);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, secStyle);
                bgfx::setUniform(m_uHighlightColor, hlCol);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_BLEND_ALPHA);
                bgfx::submit(vOpaque, m_progSolid);
            };

            const float selectedAmber[4] = {1.00f, 0.62f, 0.08f, 1.0f};
            for (const MxGeo::SmartPickHit& sel : selection.selectedHits)
                drawFaceHighlight(sel, selectedAmber, 0.68f);

            if (selection.hoveredHit.isValid() && !selection.isSelected(selection.hoveredHit))
            {
                const float hoverCyan[4] = {0.14f, 0.78f, 0.98f, 1.0f};
                drawFaceHighlight(selection.hoveredHit, hoverCyan, 0.52f);
            }

            // 0.6 自研有限元网格实体表面与三维四面体锯齿整单元剖切面渲染（支持质量云图染色，分块提交防缓冲溢出）
            if (!femSolidTris.empty())
            {
                QMatrix4x4 ident;
                const float white[4]    = {1.0f, 1.0f, 1.0f, 1.0f};
                const float camFlags[4] = {eyePos.x(), eyePos.y(), eyePos.z(), 0.0f};
                // buildViewportMeshPrimitives 已精确完成整单元锯齿剖切，此处禁用逐像素裁剪以完整保留剖断面立体四面体棱锥！
                const float noSec[4]    = {0.0f, 0.42f, 0.0f, settings.meshQualityColorMode ? 0.16f : 0.30f};
                const float zeroHl[4]   = {0.0f, 0.0f, 0.0f, 0.0f};

                constexpr uint32_t kTriChunkVerts = 54000; // 3 的整数倍
                for (uint32_t offset = 0; offset < static_cast<uint32_t>(femSolidTris.size()); offset += kTriChunkVerts)
                {
                    const uint32_t cnt = std::min(kTriChunkVerts, static_cast<uint32_t>(femSolidTris.size()) - offset);
                    if (bgfx::getAvailTransientVertexBuffer(cnt, m_solidLayout) < cnt)
                        break;
                    bgfx::TransientVertexBuffer tvb{};
                    bgfx::allocTransientVertexBuffer(&tvb, cnt, m_solidLayout);
                    std::memcpy(tvb.data, femSolidTris.data() + offset, cnt * sizeof(MxGeo::RenderSolidVertex));

                    bgfx::setTransform(ident.constData());
                    bgfx::setVertexBuffer(0, &tvb, 0, cnt);
                    bgfx::setUniform(m_uBaseColor, white);
                    bgfx::setUniform(m_uCameraAndFlags, camFlags);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, noSec);
                    bgfx::setUniform(m_uHighlightColor, zeroHl);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                                 | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA);
                    bgfx::submit(vOpaque, m_progSolid);
                }
            }
        }

        // ================= View 1: Z-Biased B-Rep 拓扑边线 + HLR 消隐虚线 + 智能推理轴心叠加 =================
        bgfx::setViewFrameBuffer(vEdges, targets.targetFb);
        bgfx::setViewRect(vEdges, 0, 0, vpW, vpH);
        bgfx::setViewClear(vEdges, BGFX_CLEAR_NONE);
        bgfx::setViewTransform(vEdges, viewMtx.constData(), projMtx.constData());
        bgfx::touch(vEdges);

        const bool drawFeatureEdges = (settings.displayMode != DisplayMode::ShadedOnly);
        if (drawFeatureEdges)
        {
            const float edgeCol[4] = {
                edgeLineRgb[0] / 255.0f,
                edgeLineRgb[1] / 255.0f,
                edgeLineRgb[2] / 255.0f,
                edgeAlpha
            };
            const float secStyle[4] = {sectionOn, 0.42f, 0.0f, 0.35f};

            for (const auto& kv : opaqueBatches)
            {
                auto itGpu = m_protoCache.find(kv.first);
                if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.edgeVb))
                    continue;
                const ProtoGpuCache& gpu = itGpu->second;

                bgfx::InstanceDataBuffer idb{};
                const uint32_t instCount = fillInstanceBuffer(kv.second, idb);
                if (instCount == 0)
                    continue;

                // 可见实线拓扑边（齐次空间微拉近 0.00045 根除 Z-Fighting）
                const float visEdgeParams[4] = {0.00045f, 0.0f, 1.0f, 0.0f};
                bgfx::setVertexBuffer(0, gpu.edgeVb);
                bgfx::setIndexBuffer(gpu.edgeIb);
                bgfx::setInstanceDataBuffer(&idb, 0, instCount);
                bgfx::setUniform(m_uBaseColor, edgeCol);
                bgfx::setUniform(m_uEdgeParams, visEdgeParams);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, secStyle);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA);
                bgfx::submit(vEdges, m_progEdgeInstanced);

                // HLR 消隐虚线模式：对被遮挡背面拓扑边以 DEPTH_TEST_GREATER 绘制虚线！
                if (settings.displayMode == DisplayMode::HiddenLineDash)
                {
                    bgfx::InstanceDataBuffer hidIdb{};
                    const uint32_t hidCount = fillInstanceBuffer(kv.second, hidIdb);
                    if (hidCount > 0)
                    {
                        const float hidCol[4]        = {0.42f, 0.50f, 0.62f, 0.55f};
                        const float hidEdgeParams[4] = {0.0f, 0.24f, 1.0f, 0.0f}; // dashDensity = 0.24 cycles/mm
                        bgfx::setVertexBuffer(0, gpu.edgeVb);
                        bgfx::setIndexBuffer(gpu.edgeIb);
                        bgfx::setInstanceDataBuffer(&hidIdb, 0, hidCount);
                        bgfx::setUniform(m_uBaseColor, hidCol);
                        bgfx::setUniform(m_uEdgeParams, hidEdgeParams);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, secStyle);
                        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                     | BGFX_STATE_DEPTH_TEST_GREATER | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA);
                        bgfx::submit(vEdges, m_progEdgeInstanced);
                    }
                }
            }
        }

        // 1.1B 自研有限元单元网格边线与多体柔性体 RBE2/RBE3 蜘蛛网耦合线（Z-Bias 防闪烁，分块提交）
        if (!femWireLines.empty())
        {
            QMatrix4x4 ident;
            const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
            const float edgeP[4] = {0.00055f, 0.0f, 1.0f, 0.0f};
            const float noSec[4] = {0.0f, 0.42f, 0.0f, 0.35f};

            constexpr uint32_t kLineChunkVerts = 60000; // 2 的整数倍
            for (uint32_t offset = 0; offset < static_cast<uint32_t>(femWireLines.size()); offset += kLineChunkVerts)
            {
                const uint32_t cnt = std::min(kLineChunkVerts, static_cast<uint32_t>(femWireLines.size()) - offset);
                if (bgfx::getAvailTransientVertexBuffer(cnt, m_edgeLayout) < cnt)
                    break;
                bgfx::TransientVertexBuffer tvb{};
                bgfx::allocTransientVertexBuffer(&tvb, cnt, m_edgeLayout);
                std::memcpy(tvb.data, femWireLines.data() + offset, cnt * sizeof(MxGeo::RenderEdgeVertex));

                bgfx::setTransform(ident.constData());
                bgfx::setVertexBuffer(0, &tvb, 0, cnt);
                bgfx::setUniform(m_uBaseColor, white);
                bgfx::setUniform(m_uEdgeParams, edgeP);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, noSec);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA);
                bgfx::submit(vEdges, m_progEdge);
            }
        }

        // 1.2 子拓扑边高亮 + 拓扑顶点标记 + 智能解析语义推理（孔轴中心线与圆心十字环）三维叠加
        {
            auto drawEdgeHighlight = [&](const MxGeo::SmartPickHit& hit, const float col[4]) {
                if (!hit.isValid() || hit.topoKind != MxGeo::TopoKind::Edge)
                    return;
                const MxGeo::AssemblyNode* n = doc.node(hit.instanceNodeId);
                if (!n || n->isSubAssembly || !doc.isNodeEffectivelyVisible(n->nodeId))
                    return;
                auto itGpu = m_protoCache.find(n->protoId);
                if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.edgeVb))
                    return;
                const ProtoGpuCache& gpu = itGpu->second;
                if (hit.subShapeIndex == 0 || hit.subShapeIndex >= gpu.edgeRanges.size())
                    return;
                const SubRange r = gpu.edgeRanges[hit.subShapeIndex];
                if (r.numIndices == 0)
                    return;

                const QMatrix4x4 worldMtx = resolveNodeWorldMatrix(n->nodeId);
                const float edgeP[4] = {0.0012f, 0.0f, 1.0f, 0.0f};
                const float secS[4]  = {sectionOn, 0.42f, 0.0f, 0.35f};
                bgfx::setTransform(worldMtx.constData());
                bgfx::setVertexBuffer(0, gpu.edgeVb);
                bgfx::setIndexBuffer(gpu.edgeIb, r.firstIndex, r.numIndices);
                bgfx::setUniform(m_uBaseColor, col);
                bgfx::setUniform(m_uEdgeParams, edgeP);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, secS);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES);
                bgfx::submit(vEdges, m_progEdge);
            };

            const float selCol[4] = {1.0f, 0.58f, 0.0f, 1.0f};
            const float hovCol[4] = {0.0f, 0.88f, 1.0f, 1.0f};
            for (const auto& sel : selection.selectedHits)
                drawEdgeHighlight(sel, selCol);
            if (selection.hoveredHit.isValid())
                drawEdgeHighlight(selection.hoveredHit, hovCol);

            // 动态构建智能推理轴心线、端面圆心捕捉十字与顶点标记（无深度遮挡，清晰透视孔心！）
            std::vector<MxGeo::RenderEdgeVertex> overlayLines;
            auto appendInferenceGizmo = [&](const MxGeo::SmartPickHit& hit, bool isHover) {
                if (!hit.isValid())
                    return;
                const uint32_t mainCol = isHover ? packAbgrColor(0, 230, 255, 255) : packAbgrColor(255, 168, 0, 255);
                const uint32_t snapCol = packAbgrColor(255, 64, 129, 255);

                if (hit.topoKind == MxGeo::TopoKind::Vertex)
                {
                    append3DCrossMarker(overlayLines, hit.worldHitPoint, 3.2f, mainCol);
                }
                if (hit.hasAnalyticInference && hit.worldFeature.hasInferredAxis())
                {
                    const QVector3D ext = hit.worldFeature.axis * 6.0f;
                    appendLineSeg(overlayLines, hit.worldFeature.axisEndA - ext, hit.worldFeature.axisEndB + ext, mainCol);
                    append3DCrossMarker(overlayLines, hit.snappedWorldCenter, 3.6f, snapCol);
                    if (hit.worldFeature.radius > 0.25)
                    {
                        append3DCircleRing(overlayLines,
                                           hit.snappedWorldCenter,
                                           hit.worldFeature.axis,
                                           static_cast<float>(hit.worldFeature.radius),
                                           mainCol);
                    }
                }
            };

            for (const auto& sel : selection.selectedHits)
                appendInferenceGizmo(sel, false);
            if (selection.hoveredHit.isValid())
                appendInferenceGizmo(selection.hoveredHit, true);

            const uint32_t nOv = static_cast<uint32_t>(overlayLines.size());
            if (nOv > 0 && bgfx::getAvailTransientVertexBuffer(nOv, m_edgeLayout) >= nOv)
            {
                bgfx::TransientVertexBuffer tvb{};
                bgfx::allocTransientVertexBuffer(&tvb, nOv, m_edgeLayout);
                std::memcpy(tvb.data, overlayLines.data(), nOv * sizeof(MxGeo::RenderEdgeVertex));

                QMatrix4x4 ident;
                const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
                const float edgeP[4] = {0.002f, 0.0f, 1.0f, 0.0f};
                const float noSec[4] = {0.0f, 0.42f, 0.0f, 0.35f};
                bgfx::setTransform(ident.constData());
                bgfx::setVertexBuffer(0, &tvb, 0, nOv);
                bgfx::setUniform(m_uBaseColor, white);
                bgfx::setUniform(m_uEdgeParams, edgeP);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, noSec);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA);
                bgfx::submit(vEdges, m_progEdge);
            }
        }

        // ================= View 2 & 3: Weighted Blended OIT 顺序无关半透明累积与合成 =================
        if (!transBatches.empty() && bgfx::isValid(targets.oitFb) && drawSolidFaces)
        {
            bgfx::setViewFrameBuffer(vOitAccum, targets.oitFb);
            bgfx::setViewRect(vOitAccum, 0, 0, vpW, vpH);
            // MRT0 清为色板 0 (0,0,0,0)，MRT1 清为色板 1 (1,1,1,1)，保留共享深度缓冲不清除！
            bgfx::setViewClear(vOitAccum, BGFX_CLEAR_COLOR, 1.0f, 0, 0, 1);
            bgfx::setViewTransform(vOitAccum, viewMtx.constData(), projMtx.constData());
            bgfx::touch(vOitAccum);

            const uint64_t oitState = BGFX_STATE_WRITE_RGB
                                    | BGFX_STATE_WRITE_A
                                    | BGFX_STATE_DEPTH_TEST_LESS
                                    | BGFX_STATE_BLEND_INDEPENDENT
                                    | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_ONE);
            const uint32_t oitRt1Blend = BGFX_STATE_BLEND_FUNC_RT_1(BGFX_STATE_BLEND_ZERO, BGFX_STATE_BLEND_INV_SRC_COLOR);

            for (const auto& kv : transBatches)
            {
                auto itGpu = m_protoCache.find(kv.first);
                if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.solidVb))
                    continue;
                const ProtoGpuCache& gpu = itGpu->second;

                bgfx::InstanceDataBuffer idb{};
                const uint32_t instCount = fillInstanceBuffer(kv.second, idb);
                if (instCount == 0)
                    continue;

                const float camFlags[4] = {eyePos.x(), eyePos.y(), eyePos.z(), 0.0f};
                const float secStyle[4] = {sectionOn, 0.42f, 0.0f, 0.40f};
                const float zeroHl[4]   = {0.0f, 0.0f, 0.0f, 0.0f};

                bgfx::setVertexBuffer(0, gpu.solidVb);
                bgfx::setIndexBuffer(gpu.solidIb);
                bgfx::setInstanceDataBuffer(&idb, 0, instCount);
                bgfx::setUniform(m_uCameraAndFlags, camFlags);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, secStyle);
                bgfx::setUniform(m_uHighlightColor, zeroHl);
                bgfx::setState(oitState, oitRt1Blend);
                bgfx::submit(vOitAccum, m_progOitAccumInst);
            }

            // View 3: 将 OIT 累积缓冲一次全屏混合回主目标帧缓冲，并补画半透明壳体轮廓边线
            bgfx::setViewFrameBuffer(vOitComp, targets.targetFb);
            bgfx::setViewRect(vOitComp, 0, 0, vpW, vpH);
            bgfx::setViewClear(vOitComp, BGFX_CLEAR_NONE);
            bgfx::setViewTransform(vOitComp, viewMtx.constData(), projMtx.constData());

            submitFullscreenQuad(m_screenQuadLayout);
            bgfx::setTexture(0, m_sOitAccum,  targets.oitAccumTex);
            bgfx::setTexture(1, m_sOitReveal, targets.oitRevealTex);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                         | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA));
            bgfx::submit(vOitComp, m_progOitBlit);

            if (drawFeatureEdges)
            {
                const float transEdgeCol[4] = {0.22f, 0.38f, 0.58f, 0.72f};
                const float visEdgeParams[4] = {0.0005f, 0.0f, 1.0f, 0.0f};
                const float secStyle[4] = {sectionOn, 0.42f, 0.0f, 0.35f};

                for (const auto& kv : transBatches)
                {
                    auto itGpu = m_protoCache.find(kv.first);
                    if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.edgeVb))
                        continue;
                    const ProtoGpuCache& gpu = itGpu->second;

                    bgfx::InstanceDataBuffer idb{};
                    const uint32_t instCount = fillInstanceBuffer(kv.second, idb);
                    if (instCount == 0)
                        continue;

                    bgfx::setVertexBuffer(0, gpu.edgeVb);
                    bgfx::setIndexBuffer(gpu.edgeIb);
                    bgfx::setInstanceDataBuffer(&idb, 0, instCount);
                    bgfx::setUniform(m_uBaseColor, transEdgeCol);
                    bgfx::setUniform(m_uEdgeParams, visEdgeParams);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, secStyle);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                 | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA);
                    bgfx::submit(vOitComp, m_progEdgeInstanced);
                }
            }
        }

        // ================= View 4: 2D/3D 草图自由度实时着色 + 空间最小距离标尺 + 3D Transform Gizmo =================
        {
            std::vector<MxGeo::RenderSolidVertex> gizmoTris;
            std::vector<MxGeo::RenderEdgeVertex>  gizmoLines;

            if (selection.activeSketch && selection.activeSketch->isActiveInViewport())
            {
                selection.activeSketch->buildViewportOverlayLines(gizmoLines, true);
            }

            if (selection.activeMeasurement.valid)
            {
                const uint32_t dimCol = packAbgrColor(236, 72, 153, 255);  // 醒目品红空间测距连线
                const uint32_t endCol = packAbgrColor(250, 204, 21, 255);  // 金色端点十字靶标
                appendLineSeg(gizmoLines,
                              selection.activeMeasurement.worldPointA,
                              selection.activeMeasurement.worldPointB,
                              dimCol);
                append3DCrossMarker(gizmoLines, selection.activeMeasurement.worldPointA, 3.8f, endCol);
                append3DCrossMarker(gizmoLines, selection.activeMeasurement.worldPointB, 3.8f, endCol);
            }

            if (selection.transformGizmo && selection.transformGizmo->isEnabled()
                && selection.transformGizmo->targetNodeId() != 0)
            {
                const float worldScale = selection.transformGizmo->computeWorldScale(camera, targets.height);
                selection.transformGizmo->buildRenderGeometry(worldScale, gizmoTris, gizmoLines);
            }

            if (!gizmoTris.empty() || !gizmoLines.empty())
            {
                bgfx::setViewFrameBuffer(vGizmo, targets.targetFb);
                bgfx::setViewRect(vGizmo, 0, 0, vpW, vpH);
                // 仅清除深度缓冲使三维操纵器、草图与测距标尺始终清晰透视呈现于实体与 OIT 半透明层之上
                bgfx::setViewClear(vGizmo, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
                bgfx::setViewTransform(vGizmo, viewMtx.constData(), projMtx.constData());
                bgfx::touch(vGizmo);

                QMatrix4x4 ident;
                const float white[4]  = {1.0f, 1.0f, 1.0f, 1.0f};
                const float noSec[4]  = {0.0f, 0.40f, 0.0f, 0.28f};
                const float zeroHl[4] = {0.0f, 0.0f, 0.0f, 0.0f};

                const uint32_t nGzTri = static_cast<uint32_t>(gizmoTris.size());
                if (nGzTri > 0 && bgfx::getAvailTransientVertexBuffer(nGzTri, m_solidLayout) >= nGzTri)
                {
                    bgfx::TransientVertexBuffer tvb{};
                    bgfx::allocTransientVertexBuffer(&tvb, nGzTri, m_solidLayout);
                    std::memcpy(tvb.data, gizmoTris.data(), nGzTri * sizeof(MxGeo::RenderSolidVertex));

                    const float camFlags[4] = {eyePos.x(), eyePos.y(), eyePos.z(), 0.0f};
                    bgfx::setTransform(ident.constData());
                    bgfx::setVertexBuffer(0, &tvb, 0, nGzTri);
                    bgfx::setUniform(m_uBaseColor, white);
                    bgfx::setUniform(m_uCameraAndFlags, camFlags);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, noSec);
                    bgfx::setUniform(m_uHighlightColor, zeroHl);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                                 | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA);
                    bgfx::submit(vGizmo, m_progSolid);
                }

                const uint32_t nGzLine = static_cast<uint32_t>(gizmoLines.size());
                if (nGzLine > 0 && bgfx::getAvailTransientVertexBuffer(nGzLine, m_edgeLayout) >= nGzLine)
                {
                    bgfx::TransientVertexBuffer tvb{};
                    bgfx::allocTransientVertexBuffer(&tvb, nGzLine, m_edgeLayout);
                    std::memcpy(tvb.data, gizmoLines.data(), nGzLine * sizeof(MxGeo::RenderEdgeVertex));

                    const float edgeP[4] = {0.001f, 0.0f, 1.0f, 0.0f};
                    bgfx::setTransform(ident.constData());
                    bgfx::setVertexBuffer(0, &tvb, 0, nGzLine);
                    bgfx::setUniform(m_uBaseColor, white);
                    bgfx::setUniform(m_uEdgeParams, edgeP);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, noSec);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                 | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA);
                    bgfx::submit(vGizmo, m_progEdge);
                }
            }
        }

        // ================= View 5: 右上角 MxSim 原版半透明品牌水印 (替代旧方块 ViewCube) =================
        ensureBrandLogoTexture();
        if (settings.showBrandLogo && bgfx::isValid(m_brandLogoTex) && vpW > 200 && vpH > 160)
        {
            const int logoH = std::clamp(static_cast<int>(std::lround(vpH * 0.036)), 30, 118);
            const double aspect = (m_brandLogoHeight > 0)
                ? (static_cast<double>(m_brandLogoWidth) / static_cast<double>(m_brandLogoHeight))
                : (444.0 / 138.0);
            const int logoW = std::max(48, static_cast<int>(std::lround(logoH * aspect)));
            const int marginR = std::clamp(static_cast<int>(std::lround(vpH * 0.018)), 12, 42);
            const int marginT = std::clamp(static_cast<int>(std::lround(vpH * 0.015)), 10, 36);
            const int16_t lx = static_cast<int16_t>(std::max(0, int(vpW) - logoW - marginR));
            const int16_t ly = static_cast<int16_t>(marginT);

            bgfx::setViewFrameBuffer(vViewCube, targets.targetFb);
            bgfx::setViewRect(vViewCube, lx, ly, static_cast<uint16_t>(logoW), static_cast<uint16_t>(logoH));
            bgfx::setViewClear(vViewCube, BGFX_CLEAR_NONE);

            submitFullscreenQuad(m_screenQuadLayout);
            const float logoParams[4] = {
                (curTheme == MxFunctions::UiPalette::Theme::Dark) ? 1.0f : 0.0f,
                1.0f,
                0.0f,
                0.0f
            };
            bgfx::setTexture(0, m_sLogoTex, m_brandLogoTex);
            bgfx::setUniform(m_uLogoParams, logoParams);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                         | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA));
            bgfx::submit(vViewCube, m_progHudLogo);
        }

        // ================= View 6: 左下角 MxSim 原版可点击交互式三维 X/Y/Z 坐标轴与等轴测青色球 =================
        if (settings.showCoordTriad && vpW > 160 && vpH > 160)
        {
            int trXi = 0, trYi = 0, triadSizeI = 96;
            computeCoordTriadMetrics(vpW, vpH, trXi, trYi, triadSizeI);
            const int16_t trX = static_cast<int16_t>(trXi);
            const int16_t trY = static_cast<int16_t>(trYi);
            const uint16_t trS = static_cast<uint16_t>(triadSizeI);

            bgfx::setViewFrameBuffer(vTriad, targets.targetFb);
            bgfx::setViewRect(vTriad, trX, trY, trS, trS);
            bgfx::setViewClear(vTriad, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);

            const MxCamera triadCam = makeCoordTriadCamera(camera);
            const QMatrix4x4 trView = triadCam.viewMatrix();
            const QMatrix4x4 trProj = triadCam.projectionMatrix(triadSizeI, triadSizeI, m_homogeneousDepth);
            const QVector3D trEye   = triadCam.eyePosition();
            bgfx::setViewTransform(vTriad, trView.constData(), trProj.constData());

            const TriadHitZone hov = settings.hoveredTriadZone;
            const uint32_t colX    = (hov == TriadHitZone::PosX) ? packAbgrColor(255, 96, 86, 255)  : packAbgrColor(220, 62, 54, 255);
            const uint32_t colY    = (hov == TriadHitZone::PosY) ? packAbgrColor(76, 214, 106, 255) : packAbgrColor(48, 168, 78, 255);
            const uint32_t colZ    = (hov == TriadHitZone::PosZ) ? packAbgrColor(82, 158, 255, 255) : packAbgrColor(42, 118, 222, 255);
            const uint32_t colNegX = (hov == TriadHitZone::NegX) ? packAbgrColor(255, 118, 108, 255) : packAbgrColor(208, 108, 102, 235);
            const uint32_t colNegY = (hov == TriadHitZone::NegY) ? packAbgrColor(96, 224, 126, 255) : packAbgrColor(102, 178, 120, 235);
            const uint32_t colNegZ = (hov == TriadHitZone::NegZ) ? packAbgrColor(112, 176, 255, 255) : packAbgrColor(102, 146, 212, 235);
            const uint32_t colIso  = (hov == TriadHitZone::Isometric) ? packAbgrColor(64, 226, 238, 255) : packAbgrColor(32, 168, 184, 255);
            const uint32_t colHub  = packAbgrColor(186, 196, 210, 255);

            std::vector<MxGeo::RenderSolidVertex> triadTris;
            triadTris.reserve(4200);
            appendSolidConeArrow(triadTris, QVector3D(0, 0, 0), QVector3D(1, 0, 0), 0.86f,
                                 (hov == TriadHitZone::PosX) ? 0.046f : 0.038f, 0.27f,
                                 (hov == TriadHitZone::PosX) ? 0.115f : 0.098f, colX);
            appendSolidConeArrow(triadTris, QVector3D(0, 0, 0), QVector3D(0, 1, 0), 0.86f,
                                 (hov == TriadHitZone::PosY) ? 0.046f : 0.038f, 0.27f,
                                 (hov == TriadHitZone::PosY) ? 0.115f : 0.098f, colY);
            appendSolidConeArrow(triadTris, QVector3D(0, 0, 0), QVector3D(0, 0, 1), 0.86f,
                                 (hov == TriadHitZone::PosZ) ? 0.046f : 0.038f, 0.27f,
                                 (hov == TriadHitZone::PosZ) ? 0.115f : 0.098f, colZ);

            // 原点球 + 等轴测青色交互圆球 (0.46, 0.46, 0.46) + 负向 -X/-Y/-Z 反向视角圆球
            appendSolidSphere(triadTris, QVector3D(0.0f, 0.0f, 0.0f), 0.075f, colHub, 10, 14);
            appendSolidSphere(triadTris, QVector3D(0.46f, 0.46f, 0.46f),
                              (hov == TriadHitZone::Isometric) ? 0.160f : 0.136f, colIso, 14, 20);
            appendSolidSphere(triadTris, QVector3D(-0.36f, 0.0f, 0.0f),
                              (hov == TriadHitZone::NegX) ? 0.105f : 0.082f, colNegX, 10, 14);
            appendSolidSphere(triadTris, QVector3D(0.0f, -0.36f, 0.0f),
                              (hov == TriadHitZone::NegY) ? 0.105f : 0.082f, colNegY, 10, 14);
            appendSolidSphere(triadTris, QVector3D(0.0f, 0.0f, -0.36f),
                              (hov == TriadHitZone::NegZ) ? 0.105f : 0.082f, colNegZ, 10, 14);

            const uint32_t nTrTri = static_cast<uint32_t>(triadTris.size());
            if (nTrTri > 0 && bgfx::getAvailTransientVertexBuffer(nTrTri, m_solidLayout) >= nTrTri)
            {
                bgfx::TransientVertexBuffer tvb{};
                bgfx::allocTransientVertexBuffer(&tvb, nTrTri, m_solidLayout);
                std::memcpy(tvb.data, triadTris.data(), nTrTri * sizeof(MxGeo::RenderSolidVertex));

                QMatrix4x4 ident;
                const float white[4]    = {1.0f, 1.0f, 1.0f, 1.0f};
                const float camFlags[4] = {trEye.x(), trEye.y(), trEye.z(), 0.0f};
                const float noSec[4]    = {0.0f, 0.4f, 0.0f, 0.25f};
                const float zeroHl[4]   = {0.0f, 0.0f, 0.0f, 0.0f};
                bgfx::setTransform(ident.constData());
                bgfx::setVertexBuffer(0, &tvb, 0, nTrTri);
                bgfx::setUniform(m_uBaseColor, white);
                bgfx::setUniform(m_uCameraAndFlags, camFlags);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, noSec);
                bgfx::setUniform(m_uHighlightColor, zeroHl);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS);
                bgfx::submit(vTriad, m_progSolid);
            }

            // 负向轴细连杆 + 朝向屏幕的 X / Y / Z 字母矢量标签
            std::vector<MxGeo::RenderEdgeVertex> triadLines;
            appendLineSeg(triadLines, QVector3D(0, 0, 0), QVector3D(-0.36f, 0, 0), colNegX);
            appendLineSeg(triadLines, QVector3D(0, 0, 0), QVector3D(0, -0.36f, 0), colNegY);
            appendLineSeg(triadLines, QVector3D(0, 0, 0), QVector3D(0, 0, -0.36f), colNegZ);

            const QVector3D camR = triadCam.rightDir();
            const QVector3D camU = triadCam.upDir();
            const float ls = 0.135f;

            // 'X'
            {
                const QVector3D cx(1.36f, 0.0f, 0.0f);
                appendLineSeg(triadLines, cx - camR * ls - camU * ls, cx + camR * ls + camU * ls, colX);
                appendLineSeg(triadLines, cx - camR * ls + camU * ls, cx + camR * ls - camU * ls, colX);
            }
            // 'Y'
            {
                const QVector3D cy(0.0f, 1.36f, 0.0f);
                appendLineSeg(triadLines, cy - camR * ls + camU * ls, cy, colY);
                appendLineSeg(triadLines, cy + camR * ls + camU * ls, cy, colY);
                appendLineSeg(triadLines, cy, cy - camU * (ls * 1.15f), colY);
            }
            // 'Z'
            {
                const QVector3D cz(0.0f, 0.0f, 1.36f);
                appendLineSeg(triadLines, cz - camR * ls + camU * ls, cz + camR * ls + camU * ls, colZ);
                appendLineSeg(triadLines, cz + camR * ls + camU * ls, cz - camR * ls - camU * ls, colZ);
                appendLineSeg(triadLines, cz - camR * ls - camU * ls, cz + camR * ls - camU * ls, colZ);
            }

            const uint32_t nTrLine = static_cast<uint32_t>(triadLines.size());
            if (nTrLine > 0 && bgfx::getAvailTransientVertexBuffer(nTrLine, m_edgeLayout) >= nTrLine)
            {
                bgfx::TransientVertexBuffer tvb{};
                bgfx::allocTransientVertexBuffer(&tvb, nTrLine, m_edgeLayout);
                std::memcpy(tvb.data, triadLines.data(), nTrLine * sizeof(MxGeo::RenderEdgeVertex));
                QMatrix4x4 ident;
                const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
                const float edgeP[4] = {0.002f, 0.0f, 1.0f, 0.0f};
                const float noSec[4] = {0.0f, 0.4f, 0.0f, 0.2f};
                bgfx::setTransform(ident.constData());
                bgfx::setVertexBuffer(0, &tvb, 0, nTrLine);
                bgfx::setUniform(m_uBaseColor, white);
                bgfx::setUniform(m_uEdgeParams, edgeP);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, noSec);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA);
                bgfx::submit(vTriad, m_progEdge);
            }
        }

        // ================= View 7: 左上角前后处理统一科学色标图例与时间步/峰值热点 HUD =================
        if (selection.postState && selection.postState->legendHud.visible && vpW > 280 && vpH > 260)
        {
            const bool isDark = (curTheme == MxFunctions::UiPalette::Theme::Dark);
            syncHudLegendTexture(selection.postState->legendHud, isDark, vpH);
            if (bgfx::isValid(m_hudLegendTex) && m_hudLegendWidth > 0 && m_hudLegendHeight > 0)
            {
                const int16_t hx = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(vpH * 0.016)), 10, 32));
                const int16_t hy = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(vpH * 0.016)), 10, 32));
                const uint16_t hw = static_cast<uint16_t>(std::min<int>(m_hudLegendWidth,  vpW - hx));
                const uint16_t hh = static_cast<uint16_t>(std::min<int>(m_hudLegendHeight, vpH - hy));

                bgfx::setViewFrameBuffer(vHudLegend, targets.targetFb);
                bgfx::setViewRect(vHudLegend, hx, hy, hw, hh);
                bgfx::setViewClear(vHudLegend, BGFX_CLEAR_NONE);

                submitFullscreenQuad(m_screenQuadLayout);
                const float hudParams[4] = {0.0f, 1.0f, 0.0f, 0.0f};
                bgfx::setTexture(0, m_sLogoTex, m_hudLegendTex);
                bgfx::setUniform(m_uLogoParams, hudParams);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA));
                bgfx::submit(vHudLegend, m_progHudLogo);
            }
        }
    }

    void MxBgfxContext::ensurePickTargets(int minWidth, int minHeight)
    {
        if (minWidth <= m_pickRtWidth && minHeight <= m_pickRtHeight && bgfx::isValid(m_pickFb))
            return;

        destroyPickTargets();
        m_pickRtWidth  = std::max(minWidth,  256);
        m_pickRtHeight = std::max(minHeight, 256);

        const uint16_t w = static_cast<uint16_t>(m_pickRtWidth);
        const uint16_t h = static_cast<uint16_t>(m_pickRtHeight);
        m_pickIdTex0   = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT);
        m_pickIdTex1   = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT);
        m_pickDepthTex = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::D24S8, BGFX_TEXTURE_RT);

        bgfx::Attachment atts[3];
        atts[0].init(m_pickIdTex0,   bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        atts[1].init(m_pickIdTex1,   bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        atts[2].init(m_pickDepthTex, bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        m_pickFb = bgfx::createFrameBuffer(3, atts, false);
    }

    void MxBgfxContext::destroyPickTargets()
    {
        if (bgfx::isValid(m_pickFb))       { bgfx::destroy(m_pickFb);       m_pickFb       = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_pickIdTex0))   { bgfx::destroy(m_pickIdTex0);   m_pickIdTex0   = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_pickIdTex1))   { bgfx::destroy(m_pickIdTex1);   m_pickIdTex1   = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_pickDepthTex)) { bgfx::destroy(m_pickDepthTex); m_pickDepthTex = BGFX_INVALID_HANDLE; }
        m_pickRtWidth = 0;
        m_pickRtHeight = 0;
    }

    MxGeo::SmartPickHit MxBgfxContext::pickAtPixel(const MxGeo::MxAssemblyDocument& doc,
                                                   const MxCamera& camera,
                                                   const ViewportRenderSettings& settings,
                                                   PickFilterMode filter,
                                                   int pixelX,
                                                   int pixelY,
                                                   int viewportWidth,
                                                   int viewportHeight)
    {
        MxGeo::SmartPickHit emptyHit;
        if (!m_initialized || viewportWidth < 4 || viewportHeight < 4)
            return emptyHit;
        if (pixelX < 0 || pixelY < 0 || pixelX >= viewportWidth || pixelY >= viewportHeight)
            return emptyHit;

        syncDocumentGpuCache(doc);
        ensurePickTargets(viewportWidth, viewportHeight);

        const int scX = std::clamp(pixelX - kPickHalfRadius, 0, std::max(0, m_pickRtWidth  - static_cast<int>(kPickWindowSize)));
        const int scY = std::clamp(pixelY - kPickHalfRadius, 0, std::max(0, m_pickRtHeight - static_cast<int>(kPickWindowSize)));
        const int centerLocalX = std::clamp(pixelX - scX, 0, static_cast<int>(kPickWindowSize) - 1);
        const int centerLocalY = std::clamp(pixelY - scY, 0, static_cast<int>(kPickWindowSize) - 1);

        const bgfx::ViewId vPick = 240;
        const bgfx::ViewId vBlit = 241;
        const QMatrix4x4 viewMtx = camera.viewMatrix();
        const QMatrix4x4 projMtx = camera.projectionMatrix(viewportWidth, viewportHeight, m_homogeneousDepth);

        bgfx::setViewFrameBuffer(vPick, m_pickFb);
        bgfx::setViewRect(vPick, 0, 0, static_cast<uint16_t>(viewportWidth), static_cast<uint16_t>(viewportHeight));
        bgfx::setViewScissor(vPick, static_cast<uint16_t>(scX), static_cast<uint16_t>(scY), kPickWindowSize, kPickWindowSize);
        bgfx::setViewClear(vPick, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x00000000, 1.0f, 0);
        bgfx::setViewTransform(vPick, viewMtx.constData(), projMtx.constData());
        bgfx::touch(vPick);

        const QVector3D secN = settings.sectionNormal.normalized();
        const float sectionPlaneVec[4] = {secN.x(), secN.y(), secN.z(), -settings.sectionOffset};
        const float sectionStyleVec[4] = {settings.sectionEnabled ? 1.0f : 0.0f, 0.42f, 0.0f, 0.0f};

        // 按 protoId 聚合全部可见实例，i_data4.x 写入精确 instanceNodeId
        struct PickInst
        {
            uint32_t nodeId;
            QMatrix4x4 worldMtx;
        };
        std::unordered_map<uint32_t, std::vector<PickInst>> batches;
        for (const MxGeo::AssemblyNode& n : doc.nodes())
        {
            if (n.isSubAssembly || n.protoId == 0 || !doc.isNodeEffectivelyVisible(n.nodeId))
                continue;
            batches[n.protoId].push_back({n.nodeId, doc.effectiveWorldMatrix(n.nodeId, settings.explosionFactor)});
        }

        auto allocPickInstances = [](const std::vector<PickInst>& list, bgfx::InstanceDataBuffer& outIdb) -> uint32_t {
            const uint32_t avail = bgfx::getAvailInstanceDataBuffer(static_cast<uint32_t>(list.size()), kInstanceStride);
            if (avail == 0)
                return 0;
            bgfx::allocInstanceDataBuffer(&outIdb, avail, kInstanceStride);
            for (uint32_t i = 0; i < avail; ++i)
            {
                float* dst = reinterpret_cast<float*>(outIdb.data + i * kInstanceStride);
                std::memcpy(dst, list[i].worldMtx.constData(), 16 * sizeof(float));
                dst[16] = static_cast<float>(list[i].nodeId);
                dst[17] = 0.0f;
                dst[18] = 0.0f;
                dst[19] = 1.0f;
            }
            return avail;
        };

        // 1. 绘制三角面（既写入 Face ID，也建立精确深度遮挡缓冲防止误拾取背面边线）
        for (const auto& kv : batches)
        {
            auto itGpu = m_protoCache.find(kv.first);
            if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.solidVb))
                continue;
            const ProtoGpuCache& gpu = itGpu->second;

            bgfx::InstanceDataBuffer idb{};
            const uint32_t instCount = allocPickInstances(kv.second, idb);
            if (instCount == 0)
                continue;

            const float pickFaceEnt[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            bgfx::setVertexBuffer(0, gpu.solidVb);
            bgfx::setIndexBuffer(gpu.solidIb);
            bgfx::setInstanceDataBuffer(&idb, 0, instCount);
            bgfx::setUniform(m_uPickEntity, pickFaceEnt);
            bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
            bgfx::setUniform(m_uSectionStyle, sectionStyleVec);
            // 若过滤器仅拾取边/点，仅写深度缓冲做精确遮挡剔除，不写 Face 颜色 ID
            const uint64_t writeMask = (filter == PickFilterMode::EdgeOnly || filter == PickFilterMode::VertexOnly)
                ? BGFX_STATE_WRITE_Z
                : (BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z);
            bgfx::setState(writeMask | BGFX_STATE_DEPTH_TEST_LESS);
            bgfx::submit(vPick, m_progPickInstanced);
        }

        // 2. 绘制拓扑特征边（允许 6px 邻域磁性拾取）
        if (filter == PickFilterMode::SmartAll || filter == PickFilterMode::EdgeOnly)
        {
            for (const auto& kv : batches)
            {
                auto itGpu = m_protoCache.find(kv.first);
                if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.edgeVb))
                    continue;
                const ProtoGpuCache& gpu = itGpu->second;

                bgfx::InstanceDataBuffer idb{};
                const uint32_t instCount = allocPickInstances(kv.second, idb);
                if (instCount == 0)
                    continue;

                const float pickEdgeEnt[4] = {0.0f, 0.0f, 0.0008f, 1.0f};
                bgfx::setVertexBuffer(0, gpu.edgeVb);
                bgfx::setIndexBuffer(gpu.edgeIb);
                bgfx::setInstanceDataBuffer(&idb, 0, instCount);
                bgfx::setUniform(m_uPickEntity, pickEdgeEnt);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, sectionStyleVec);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES);
                bgfx::submit(vPick, m_progPickInstanced);
            }
        }

        // 3. 将 17x17 局部窗口 Blit 至 CPU 回读纹理并同步冲刷 GPU 队列（不翻转任何窗口 SwapChain）
        bgfx::setViewRect(vBlit, 0, 0, kPickWindowSize, kPickWindowSize);
        bgfx::TextureRegion src0, dst0, src1, dst1;
        src0.init(m_pickIdTex0, static_cast<uint16_t>(scX), static_cast<uint16_t>(scY), kPickWindowSize, kPickWindowSize);
        dst0.init(m_pickReadback0, 0, 0, kPickWindowSize, kPickWindowSize);
        src1.init(m_pickIdTex1, static_cast<uint16_t>(scX), static_cast<uint16_t>(scY), kPickWindowSize, kPickWindowSize);
        dst1.init(m_pickReadback1, 0, 0, kPickWindowSize, kPickWindowSize);
        bgfx::blit(vBlit, dst0, src0);
        bgfx::blit(vBlit, dst1, src1);

        std::array<uint8_t, kPickWindowSize * kPickWindowSize * 4> buf0{};
        std::array<uint8_t, kPickWindowSize * kPickWindowSize * 4> buf1{};
        bgfx::TextureRegion readReg0, readReg1;
        readReg0.init(m_pickReadback0);
        readReg1.init(m_pickReadback1);
        const uint32_t ready0 = bgfx::read(readReg0, buf0.data());
        const uint32_t ready1 = bgfx::read(readReg1, buf1.data());
        const uint32_t targetFrame = std::max(ready0, ready1);
        for (int guard = 0; guard < 4; ++guard)
        {
            if (bgfx::frame(BGFX_FRAME_FLUSH) >= targetFrame)
                break;
        }

        QVector3D rayOrig, rayDir;
        camera.screenRay(static_cast<float>(pixelX), static_cast<float>(pixelY),
                         viewportWidth, viewportHeight, rayOrig, rayDir, m_homogeneousDepth);

        // 4. 屏幕空间 8px 拓扑顶点高优先级捕捉（对落在当前可见件附近的拓扑顶点做精确屏幕距离检测）
        if (filter == PickFilterMode::SmartAll || filter == PickFilterMode::VertexOnly)
        {
            uint32_t bestVNode = 0;
            uint32_t bestVIdx  = 0;
            float bestDist2 = 64.0f; // 8px 半径平方

            for (const MxGeo::AssemblyNode& n : doc.nodes())
            {
                if (n.isSubAssembly || n.protoId == 0 || !doc.isNodeEffectivelyVisible(n.nodeId))
                    continue;
                const MxGeo::PartPrototype* proto = doc.prototype(n.protoId);
                if (!proto)
                    continue;
                const QMatrix4x4 worldMtx = doc.effectiveWorldMatrix(n.nodeId, settings.explosionFactor);
                for (std::size_t vi = 1; vi < proto->topoVertexPoints.size(); ++vi)
                {
                    const QVector3D wp = worldMtx.map(proto->topoVertexPoints[vi]);
                    if (settings.sectionEnabled && (QVector3D::dotProduct(wp, secN) - settings.sectionOffset) > 0.0f)
                        continue;
                    QPointF sp;
                    if (!camera.worldToScreen(wp, viewportWidth, viewportHeight, sp, nullptr, m_homogeneousDepth))
                        continue;
                    const float dx = static_cast<float>(sp.x()) - static_cast<float>(pixelX);
                    const float dy = static_cast<float>(sp.y()) - static_cast<float>(pixelY);
                    const float d2 = dx * dx + dy * dy;
                    if (d2 < bestDist2)
                    {
                        // 校验该零件确实在当前 17x17 GPU 可见窗口中出现（排除被完全遮挡的背面顶点）
                        bool nodeVisibleInWindow = false;
                        for (std::size_t p = 0; p < kPickWindowSize * kPickWindowSize; ++p)
                        {
                            if (unpackId24(&buf0[p * 4]) == n.nodeId)
                            {
                                nodeVisibleInWindow = true;
                                break;
                            }
                        }
                        if (nodeVisibleInWindow)
                        {
                            bestDist2 = d2;
                            bestVNode = n.nodeId;
                            bestVIdx  = static_cast<uint32_t>(vi);
                        }
                    }
                }
            }

            if (bestVNode != 0)
                return doc.enrichGpuPickHit(bestVNode, MxGeo::TopoKind::Vertex, bestVIdx, rayOrig, rayDir, settings.explosionFactor);
            if (filter == PickFilterMode::VertexOnly)
                return emptyHit;
        }

        // 5. 在 17x17 GPU MRT 窗口内按 边 (6px) > 面 (中心 2px) 优先级解析最佳子拓扑命中
        uint32_t bestEdgeNode = 0, bestEdgeSub = 0;
        int bestEdgeDist2 = 37; // 6px 半径
        uint32_t bestFaceNode = 0, bestFaceSub = 0;
        int bestFaceDist2 = 9;  // 2px 容差

        for (int y = 0; y < static_cast<int>(kPickWindowSize); ++y)
        {
            for (int x = 0; x < static_cast<int>(kPickWindowSize); ++x)
            {
                const std::size_t off = static_cast<std::size_t>(y * kPickWindowSize + x) * 4;
                const uint32_t instId  = unpackId24(&buf0[off]);
                const uint32_t subCode = unpackId24(&buf1[off]);
                if (instId == 0 || subCode == 0)
                    continue;

                MxGeo::TopoKind kind = MxGeo::TopoKind::None;
                uint32_t subIdx = 0;
                MxGeo::decodeSubShapeCode(subCode, kind, subIdx);
                const int d2 = (x - centerLocalX) * (x - centerLocalX) + (y - centerLocalY) * (y - centerLocalY);

                if (kind == MxGeo::TopoKind::Edge && d2 < bestEdgeDist2)
                {
                    bestEdgeDist2 = d2;
                    bestEdgeNode  = instId;
                    bestEdgeSub   = subIdx;
                }
                else if (kind == MxGeo::TopoKind::Face && d2 < bestFaceDist2)
                {
                    bestFaceDist2 = d2;
                    bestFaceNode  = instId;
                    bestFaceSub   = subIdx;
                }
            }
        }

        if ((filter == PickFilterMode::SmartAll || filter == PickFilterMode::EdgeOnly) && bestEdgeNode != 0)
            return doc.enrichGpuPickHit(bestEdgeNode, MxGeo::TopoKind::Edge, bestEdgeSub, rayOrig, rayDir, settings.explosionFactor);

        if (filter == PickFilterMode::PartOnly && bestFaceNode != 0)
            return doc.enrichGpuPickHit(bestFaceNode, MxGeo::TopoKind::Part, 1, rayOrig, rayDir, settings.explosionFactor);

        if ((filter == PickFilterMode::SmartAll || filter == PickFilterMode::FaceOnly) && bestFaceNode != 0)
            return doc.enrichGpuPickHit(bestFaceNode, MxGeo::TopoKind::Face, bestFaceSub, rayOrig, rayDir, settings.explosionFactor);

        return emptyHit;
    }

    QImage MxBgfxContext::renderOffscreenImage(const MxGeo::MxAssemblyDocument& doc,
                                               const MxCamera& camera,
                                               const ViewportRenderSettings& settings,
                                               const SceneSelectionState& selection,
                                               int width,
                                               int height)
    {
        if (!m_initialized || width < 8 || height < 8)
            return QImage();

        // 2x2 超采样离屏抗锯齿 (2x SSAA)：上限提升至 8192 支持 2560x1600 / 4K 视口完整 2x 超采样
        const int ssWidth  = std::clamp(width  * 2, 16, 8192);
        const int ssHeight = std::clamp(height * 2, 16, 8192);
        const uint16_t w = static_cast<uint16_t>(ssWidth);
        const uint16_t h = static_cast<uint16_t>(ssHeight);

        bgfx::TextureHandle colorTex  = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA8,   BGFX_TEXTURE_RT);
        bgfx::TextureHandle depthTex  = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::D24S8,   BGFX_TEXTURE_RT);
        bgfx::TextureHandle accumTex  = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA16F, BGFX_TEXTURE_RT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
        bgfx::TextureHandle revealTex = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::R8,      BGFX_TEXTURE_RT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
        bgfx::TextureHandle readTex   = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA8,   BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);

        bgfx::Attachment mainAtts[2];
        mainAtts[0].init(colorTex, bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        mainAtts[1].init(depthTex, bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        bgfx::FrameBufferHandle targetFb = bgfx::createFrameBuffer(2, mainAtts, false);

        bgfx::Attachment oitAtts[3];
        oitAtts[0].init(accumTex,  bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        oitAtts[1].init(revealTex, bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        oitAtts[2].init(depthTex,  bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        bgfx::FrameBufferHandle oitFb = bgfx::createFrameBuffer(3, oitAtts, false);

        ViewportTargets targets;
        targets.targetFb     = targetFb;
        targets.oitFb        = oitFb;
        targets.oitAccumTex  = accumTex;
        targets.oitRevealTex = revealTex;
        targets.depthTex     = depthTex;
        targets.width        = ssWidth;
        targets.height       = ssHeight;

        const bgfx::ViewId baseView = 220;
        const bgfx::ViewId blitView = 228;
        submitViewportPasses(baseView, targets, doc, camera, settings, selection);

        bgfx::setViewRect(blitView, 0, 0, w, h);
        bgfx::TextureRegion srcReg, dstReg, readReg;
        srcReg.init(colorTex, 0, 0, w, h);
        dstReg.init(readTex,  0, 0, w, h);
        readReg.init(readTex);
        bgfx::blit(blitView, dstReg, srcReg);

        QImage ssImg(ssWidth, ssHeight, QImage::Format_RGBA8888);
        const uint32_t readyFrame = bgfx::read(readReg, ssImg.bits());
        for (int guard = 0; guard < 4; ++guard)
        {
            if (bgfx::frame(BGFX_FRAME_FLUSH) >= readyFrame)
                break;
        }

        if (bgfx::isValid(oitFb))     bgfx::destroy(oitFb);
        if (bgfx::isValid(targetFb))  bgfx::destroy(targetFb);
        if (bgfx::isValid(readTex))   bgfx::destroy(readTex);
        if (bgfx::isValid(revealTex)) bgfx::destroy(revealTex);
        if (bgfx::isValid(accumTex))  bgfx::destroy(accumTex);
        if (bgfx::isValid(depthTex))  bgfx::destroy(depthTex);
        if (bgfx::isValid(colorTex))  bgfx::destroy(colorTex);

        QImage resolved = ssImg.convertToFormat(QImage::Format_RGB32);
        if (ssWidth != width || ssHeight != height)
            resolved = resolved.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        return resolved;
    }

    bool MxBgfxContext::hitTestCoordTriad(const MxCamera& camera,
                                          int pixelX,
                                          int pixelY,
                                          int viewportWidth,
                                          int viewportHeight,
                                          StandardView& outView,
                                          TriadHitZone* outZone) const
    {
        if (outZone)
            *outZone = TriadHitZone::None;
        if (viewportWidth <= 160 || viewportHeight <= 160)
            return false;

        int trX = 0, trY = 0, trSize = 96;
        computeCoordTriadMetrics(viewportWidth, viewportHeight, trX, trY, trSize);
        if (pixelX < trX || pixelX >= trX + trSize || pixelY < trY || pixelY >= trY + trSize)
            return false;

        const float localX = static_cast<float>(pixelX - trX);
        const float localY = static_cast<float>(pixelY - trY);
        const MxCamera triadCam = makeCoordTriadCamera(camera);

        auto pointToSegDist2 = [](float px, float py, const QPointF& a, const QPointF& b) -> float {
            const float vx = float(b.x() - a.x());
            const float vy = float(b.y() - a.y());
            const float len2 = vx * vx + vy * vy;
            float t = 0.0f;
            if (len2 > 1e-4f)
                t = std::clamp(((px - float(a.x())) * vx + (py - float(a.y())) * vy) / len2, 0.0f, 1.0f);
            const float dx = px - (float(a.x()) + t * vx);
            const float dy = py - (float(a.y()) + t * vy);
            return dx * dx + dy * dy;
        };

        struct Candidate
        {
            TriadHitZone zone;
            QVector3D anchorA;
            QVector3D anchorB;
            float tolFactor;
        };

        const std::array<Candidate, 7> cands = {{
            {TriadHitZone::Isometric, QVector3D(0.46f, 0.46f, 0.46f), QVector3D(0.46f, 0.46f, 0.46f), 0.14f},
            {TriadHitZone::PosX,      QVector3D(0.28f, 0.0f, 0.0f),   QVector3D(1.38f, 0.0f, 0.0f),   0.12f},
            {TriadHitZone::PosY,      QVector3D(0.0f, 0.28f, 0.0f),   QVector3D(0.0f, 1.38f, 0.0f),   0.12f},
            {TriadHitZone::PosZ,      QVector3D(0.0f, 0.0f, 0.28f),   QVector3D(0.0f, 0.0f, 1.38f),   0.12f},
            {TriadHitZone::NegX,      QVector3D(-0.36f, 0.0f, 0.0f),  QVector3D(-0.36f, 0.0f, 0.0f),  0.11f},
            {TriadHitZone::NegY,      QVector3D(0.0f, -0.36f, 0.0f),  QVector3D(0.0f, -0.36f, 0.0f),  0.11f},
            {TriadHitZone::NegZ,      QVector3D(0.0f, 0.0f, -0.36f),  QVector3D(0.0f, 0.0f, -0.36f),  0.11f}
        }};

        TriadHitZone bestZone = TriadHitZone::None;
        float bestScore = 1.0e30f;

        for (const auto& c : cands)
        {
            QPointF spA, spB;
            float ndcA = 0.5f, ndcB = 0.5f;
            if (!triadCam.worldToScreen(c.anchorA, trSize, trSize, spA, &ndcA, m_homogeneousDepth))
                continue;
            if (!triadCam.worldToScreen(c.anchorB, trSize, trSize, spB, &ndcB, m_homogeneousDepth))
                continue;

            const float tolPx = std::max(8.0f, static_cast<float>(trSize) * c.tolFactor);
            const float d2 = pointToSegDist2(localX, localY, spA, spB);
            if (d2 <= tolPx * tolPx)
            {
                const float normScore = std::sqrt(d2) + std::min(ndcA, ndcB) * 2.5f;
                if (normScore < bestScore)
                {
                    bestScore = normScore;
                    bestZone  = c.zone;
                }
            }
        }

        if (bestZone == TriadHitZone::None)
            return false;

        if (outZone)
            *outZone = bestZone;

        // 视线正对某正轴时再次点击该正轴，自动在正/负向之间翻转（如右视 <-> 左视、俯视 <-> 仰视）
        const QVector3D eyeDir = (camera.eyePosition() - camera.target()).normalized();
        switch (bestZone)
        {
        case TriadHitZone::PosX:
            outView = (eyeDir.x() > 0.96f) ? StandardView::Left : StandardView::Right;
            break;
        case TriadHitZone::NegX:
            outView = StandardView::Left;
            break;
        case TriadHitZone::PosY:
            outView = (eyeDir.y() > 0.96f) ? StandardView::Front : StandardView::Back;
            break;
        case TriadHitZone::NegY:
            outView = StandardView::Front;
            break;
        case TriadHitZone::PosZ:
            outView = (eyeDir.z() > 0.96f) ? StandardView::Bottom : StandardView::Top;
            break;
        case TriadHitZone::NegZ:
            outView = StandardView::Bottom;
            break;
        case TriadHitZone::Isometric:
        default:
            outView = StandardView::Isometric;
            break;
        }
        return true;
    }
} // namespace MxRender
