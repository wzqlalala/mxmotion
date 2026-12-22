#include "MeshKernel/MxMeshEngine.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "MxRulerLayout.h"
#include "RenderBgfx/MxTransformGizmo.h"
#include "Sketch/MxSketchDocument.h"

#include "UiMetrics.h"
#include "UiPalette.h"

// 由 mx_shaderc 在构建期编译生成的 D3D11 SM5.0 内嵌字节码头文件
#include "vs_cad_solid.bin.h"
#include "vs_cad_instanced.bin.h"
#include "vs_oit_instanced.bin.h"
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
#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#ifndef _WIN32
#include <dlfcn.h>
#endif

namespace MxRender
{
    namespace
    {
        constexpr uint16_t kPickWindowSize = 17;
        constexpr int kPickHalfRadius = 8;
        constexpr uint16_t kInstanceStride = 80; // 5 x vec4 (64B worldMtx + 16B color/id)

        void computeCoordTriadMetrics(int vpW, int vpH, int& outX, int& outY, int& outSize)
        {
            // 与桌面标准视口相同的轴标占位。绘制与命中共用尺寸，分屏时才收缩。
            outSize = std::clamp(std::min(vpW, vpH) / 2, 84, 126);
            const int margin = 3;
            outX = margin;
            outY = vpH - outSize - margin;
        }

        MxCamera makeCoordTriadCamera(const MxCamera& mainCam)
        {
            MxCamera triadCam;
            triadCam.setOrthographic(true);
            MxGeo::BBox3D triadBox;
            triadBox.expand(QVector3D(-1.65f, -1.65f, -1.65f));
            triadBox.expand(QVector3D( 1.65f,  1.65f,  1.65f));
            triadCam.updateSceneBounds(triadBox);
            triadCam.setTarget(QVector3D());
            triadCam.setOrientation(mainCam.orientation());
            triadCam.setDistance(5.0f);
            triadCam.setOrthoHalfHeight(1.57f);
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
            const bgfx::Caps* caps = bgfx::getCaps();
            const bool bottomLeft = caps && caps->originBottomLeft;
            const float vTop = bottomLeft ? 1.0f : 0.0f;
            const float vBot = bottomLeft ? 0.0f : 1.0f;
            v[0] = {-1.0f,  1.0f, 0.0f, 0.0f, vTop};
            v[1] = { 1.0f,  1.0f, 0.0f, 1.0f, vTop};
            v[2] = { 1.0f, -1.0f, 0.0f, 1.0f, vBot};
            v[3] = {-1.0f,  1.0f, 0.0f, 0.0f, vTop};
            v[4] = { 1.0f, -1.0f, 0.0f, 1.0f, vBot};
            v[5] = {-1.0f, -1.0f, 0.0f, 0.0f, vBot};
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
                                int segments = 128)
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

        // 支持通过环境变量 MX_RENDER_BACKEND=warp/software（或 MX_D3D11_BACKEND=warp）或命令行 --warp-software
        // 强制切换至 Windows 7 SP1 / 虚拟机 / 远程桌面零硬件显卡兼容的 D3D11 WARP 软件光栅化后端（d3d10warp.dll）
        const QString envBackend = qEnvironmentVariable("MX_RENDER_BACKEND",
                                   qEnvironmentVariable("MX_D3D11_BACKEND")).trimmed().toLower();
        bool forceWarp = (envBackend == QLatin1String("warp") ||
                          envBackend == QLatin1String("software") ||
                          envBackend == QLatin1String("cpu"));
        for (const QString& arg : QCoreApplication::arguments())
        {
            if (arg.compare(QStringLiteral("--warp-software"), Qt::CaseInsensitive) == 0)
                forceWarp = true;
        }

        bgfx::Init init;
#ifdef _WIN32
        init.type = bgfx::RendererType::Direct3D11;
        if (forceWarp)
            init.vendorId = BGFX_PCI_ID_SOFTWARE_RASTERIZER;
#else
        if (forceWarp)
            qputenv("LIBGL_ALWAYS_SOFTWARE", QByteArrayLiteral("1"));
        init.type = bgfx::RendererType::OpenGL;
        using XOpenDisplayFn = void* (*)(const char*);
        if (void* sym = ::dlsym(RTLD_DEFAULT, "XOpenDisplay"))
        {
            auto openDisp = reinterpret_cast<XOpenDisplayFn>(sym);
            init.platformData.ndt = openDisp(nullptr);
        }
#endif
        init.swapChain.nwh = nullptr; // Headless 全局主设备，各视口按原生窗口句柄独立挂载 SwapChain
        init.swapChain.width = 0;
        init.swapChain.height = 0;
        init.swapChain.formatColor = bgfx::TextureFormat::BGRA8;
        init.swapChain.formatDepthStencil = bgfx::TextureFormat::D24S8;
        // 事件驱动桌面 CAE 视口非连续死循环渲染：必须开启 BGFX_RESET_FLIP_AFTER_RENDER，使每次 bgfx::frame() 在 submit 后当帧立即调用 IDXGISwapChain::Present 呈现新画面
        init.reset = BGFX_RESET_FLIP_AFTER_RENDER;
        init.limits.minTransientVbSize = 24 * 1024 * 1024;
        init.limits.minTransientIbSize = 6 * 1024 * 1024;

        if (!bgfx::init(init))
        {
            if (!forceWarp)
            {
#ifdef _WIN32
                init.vendorId = BGFX_PCI_ID_SOFTWARE_RASTERIZER;
#else
                qputenv("LIBGL_ALWAYS_SOFTWARE", QByteArrayLiteral("1"));
#endif
                forceWarp = true;
                if (!bgfx::init(init))
                    return false;
            }
            else
            {
                return false;
            }
        }

        const bgfx::Caps* caps = bgfx::getCaps();
        m_homogeneousDepth = caps ? caps->homogeneousDepth : false;
        m_isSoftwareWarp = forceWarp || (caps && (caps->vendorId == BGFX_PCI_ID_SOFTWARE_RASTERIZER || caps->vendorId == 0x1414));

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
        m_progOitAccumInst   = createEmbeddedProgram(g_vs_oit_instanced,      g_fs_oit_accum);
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
        m_uSkyTopColor      = bgfx::createUniform("u_skyTopColor",      bgfx::UniformType::Vec4);
        m_uSkyBottomColor   = bgfx::createUniform("u_skyBottomColor",   bgfx::UniformType::Vec4);
        m_uEdgeParams       = bgfx::createUniform("u_edgeParams",       bgfx::UniformType::Vec4);
        m_uEdgeScreenOffset = bgfx::createUniform("u_edgeScreenOffset", bgfx::UniformType::Vec4);
        m_uOitParams        = bgfx::createUniform("u_oitParams",        bgfx::UniformType::Vec4);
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

    void MxBgfxContext::clearPreviewSurface()
    {
        if(bgfx::isValid(m_previewVb)){bgfx::destroy(m_previewVb);m_previewVb=BGFX_INVALID_HANDLE;}
        if(bgfx::isValid(m_previewIb)){bgfx::destroy(m_previewIb);m_previewIb=BGFX_INVALID_HANDLE;}
        m_surfaceSource.reset();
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

        clearPreviewSurface();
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
        safeDestroyUni(m_uEdgeScreenOffset);
        safeDestroyUni(m_uOitParams);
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
        if (bgfx::isValid(m_canvasAnnotTex))
        {
            bgfx::destroy(m_canvasAnnotTex);
            m_canvasAnnotTex = BGFX_INVALID_HANDLE;
        }
        m_canvasAnnotHash = 0;
        m_canvasAnnotRect = QRect();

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

    QString MxBgfxContext::adapterSummary() const
    {
        if (!m_initialized)
            return QStringLiteral("Uninitialized");
        const bgfx::Caps* caps = bgfx::getCaps();
        const uint16_t vid = caps ? caps->vendorId : 0;
        const uint16_t did = caps ? caps->deviceId : 0;
        return QStringLiteral("%1 · %2 · 厂商 0x%3 · 设备 0x%4")
            .arg(rendererName())
            .arg(m_isSoftwareWarp ? QStringLiteral("WARP Software Rasterizer") : QStringLiteral("Hardware GPU"))
            .arg(vid, 4, 16, QLatin1Char('0'))
            .arg(did, 4, 16, QLatin1Char('0'));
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
        if (!m_initialized)
            return;
        if (m_renderingFrame)
        {
            m_pendingExtraFrame = true;
            return;
        }
        if (!m_frameTimer.isActive())
            m_frameTimer.start();
    }

    void MxBgfxContext::renderAllViewportsNow()
    {
        if (!m_initialized || m_renderingFrame)
            return;
        m_renderingFrame = true;
        m_pendingExtraFrame = false;

        // 先对发生句柄或分辨率变更的视口执行 SwapChain 创建/Resize 冲刷（bgfx ResizeFrameBuffer 位于 m_cmdPost，需先冲刷生效再提交本帧绘制）
        bool anySwapChainDirty = false;
        for (MxBgfxViewport* vp : m_viewports)
        {
            if (!vp || !vp->isVisible() || vp->width() < 4 || vp->height() < 4)
                continue;
            if (vp->syncSwapChainBeforeSubmit())
                anySwapChainDirty = true;
        }
        if (anySwapChainDirty)
            bgfx::frame(BGFX_FRAME_FLUSH);

        bgfx::ViewId nextBaseView = 0;
        bool anySubmitted = false;
        for (MxBgfxViewport* vp : m_viewports)
        {
            if (!vp || !vp->isVisible() || vp->width() < 4 || vp->height() < 4)
                continue;
            if (vp->prepareAndSubmit(nextBaseView))
            {
                nextBaseView = static_cast<bgfx::ViewId>(nextBaseView + 10);
                anySubmitted = true;
            }
        }

        if (anySubmitted)
        {
            bgfx::frame();
            ++m_presentedFrameCount;
            if (const bgfx::Stats* st = bgfx::getStats())
                m_lastDrawCalls = st->numDraw;
        }
        m_renderingFrame = false;
        if (m_pendingExtraFrame && !m_frameTimer.isActive())
        {
            m_pendingExtraFrame = false;
            m_frameTimer.start();
        }
    }

    void MxBgfxContext::ensureBrandLogoTexture()
    {
        if (!m_initialized || bgfx::isValid(m_brandLogoTex))
            return;

        QImage img(QStringLiteral(":/mMainWidgets/Icon/mxsim_viewport_logo.png"));
        if (img.isNull())
        {
            const QString fallback = QCoreApplication::applicationDirPath() + QStringLiteral("/../../resources/ui/Icon/mxsim_viewport_logo.png");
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

    bool MxBgfxContext::computeFeatureHandleLabelScreenRect(const MxCamera& camera,
                                                            const FeaturePreviewGhost& fp,
                                                            int viewportWidth,
                                                            int viewportHeight,
                                                            QRect& outRect) const
    {
        outRect = QRect();
        if (!fp.active || !fp.showDirectionArrow || fp.handleLabel.isEmpty()
            || fp.arrowDirection.lengthSquared() < 1.0e-6f || viewportWidth < 32 || viewportHeight < 32)
            return false;

        const float wpp = std::max(camera.worldUnitsPerPixel(viewportHeight), 1.0e-5f);
        const float len = std::max(fp.arrowLengthMm, wpp * 46.0f);
        const QVector3D tipW = fp.arrowOrigin + fp.arrowDirection.normalized() * len;
        QPointF tipScreen;
        if (!camera.worldToScreen(tipW, viewportWidth, viewportHeight, tipScreen, nullptr, m_homogeneousDepth))
            return false;

        QFont font(MxFunctions::UiMetrics::uiFontFamily());
        font.setPixelSize(13);
        font.setWeight(QFont::DemiBold);
        const QFontMetrics fm(font);
        const int pillW = fm.horizontalAdvance(fp.handleLabel) + 28;
        const int pillH = 26;
        int rx = static_cast<int>(std::lround(tipScreen.x())) + 16;
        int ry = static_cast<int>(std::lround(tipScreen.y())) - pillH - 8;
        rx = std::clamp(rx, 8, std::max(8, viewportWidth - pillW - 8));
        ry = std::clamp(ry, 8, std::max(8, viewportHeight - pillH - 8));
        outRect = QRect(rx, ry, pillW, pillH);
        return true;
    }

    bool MxBgfxContext::syncCanvasAnnotationTexture(const MxCamera& renderCam,
                                                    const SceneSelectionState& selection,
                                                    bool darkTheme,
                                                    int vpWidth,
                                                    int vpHeight,
                                                    float worldPerPx,
                                                    float uiScale)
    {
        const auto* sk = (selection.activeSketch && selection.activeSketch->isActiveInViewport() && !selection.activeSketch->is3DSketch())
            ? selection.activeSketch
            : nullptr;
        const auto& pv = selection.sketchPreview;
        const auto& fp = selection.featurePreview;
        const bool has3DPill = fp.active && fp.showDirectionArrow && !fp.handleLabel.isEmpty() && fp.arrowDirection.lengthSquared() > 1.0e-6f;
        const bool hasMeasurements=selection.postState && selection.postState->postAnimationActive
            && !selection.postState->measurementLabels.empty() && !sk;
        const bool hasClearanceCallout = selection.postState
            && selection.postState->clearanceOverlay.active
            && selection.postState->clearanceOverlay.showCalloutHud
            && !selection.postState->clearanceOverlay.titleText.isEmpty();
        const QRect boxRect = selection.boxSelectActive
            ? selection.boxSelectRectPhysical.normalized().intersected(QRect(0, 0, vpWidth, vpHeight))
            : QRect();
        const bool hasBoxRect = boxRect.width() >= 2 && boxRect.height() >= 2;
        if (!m_initialized || (!sk && !has3DPill && !hasBoxRect && !hasClearanceCallout && !hasMeasurements) || vpWidth < 64 || vpHeight < 64)
            return false;

        struct PillEntry
        {
            QRect rect;
            QString text;
            int style = 0; // 0=硬驱动尺寸, 1=自动预览尺寸, 2=几何约束徽标, 3=捕捉提示标签, 4=橡皮筋实时尺寸, 5=光标动态输入框, 6=三维特征手柄胶丸
            bool highlighted = false;
        };

        const QString uiFam = MxFunctions::UiMetrics::uiFontFamily();
        QFont dimFont(uiFam);
        dimFont.setPixelSize(std::max(12, static_cast<int>(std::lround(12.5f * uiScale))));
        dimFont.setWeight(QFont::DemiBold);
        const QFontMetrics fmDim(dimFont);

        QFont badgeFont(uiFam);
        badgeFont.setPixelSize(std::max(12, static_cast<int>(std::lround(12.0f * uiScale))));
        badgeFont.setWeight(QFont::Bold);
        const QFontMetrics fmBadge(badgeFont);

        QFont hudFont(uiFam);
        hudFont.setPixelSize(std::max(12, static_cast<int>(std::lround(12.0f * uiScale))));
        hudFont.setWeight(QFont::Medium);
        const QFontMetrics fmHud(hudFont);

        std::vector<PillEntry> items;
        items.reserve(64);

        auto pushCenteredPill = [&](const QPointF& sp, const QString& txt, int style, bool hl = false) {
            if (txt.isEmpty()) return;
            const QFontMetrics& fm = (style == 2) ? fmBadge : ((style == 5) ? fmHud : fmDim);
            const int padX = static_cast<int>(std::lround(((style == 2) ? 5.5f : 9.5f) * uiScale));
            const int h    = static_cast<int>(std::lround(((style == 2) ? 18.0f : 23.0f) * uiScale));
            const int w    = std::max(h, fm.horizontalAdvance(txt) + padX * 2);
            const int x    = static_cast<int>(std::lround(sp.x())) - w / 2;
            const int y    = static_cast<int>(std::lround(sp.y())) - h / 2;
            if (x + w < 2 || y + h < 2 || x >= vpWidth - 2 || y >= vpHeight - 2)
                return;
            items.push_back({QRect(x, y, w, h), txt, style, hl});
        };

        if (sk)
        {
            const float logicalWpp = worldPerPx * uiScale;
            if (sk->showDimensionsOnCanvas())
            {
                const auto callouts = sk->collectDimensionCallouts(logicalWpp);
                for (const auto& dc : callouts)
                {
                    QPointF sp;
                    if (renderCam.worldToScreen(dc.labelWorld, vpWidth, vpHeight, sp, nullptr, m_homogeneousDepth))
                        pushCenteredPill(sp, dc.displayText, dc.isAutoPreview ? 1 : 0);
                }
            }
            if (sk->showConstraintsOnCanvas())
            {
                const auto badges = sk->collectConstraintBadges(logicalWpp);
                for (const auto& bg : badges)
                {
                    QPointF sp;
                    if (renderCam.worldToScreen(bg.badgeWorld, vpWidth, vpHeight, sp, nullptr, m_homogeneousDepth))
                        pushCenteredPill(sp, bg.symbolText, 2);
                }
            }

            // 绘图过程实时橡皮筋尺寸与光标跟随动态输入框（无需按键即全程实时显示，按数字键直接接管输入）
            if (pv.hasHover && pv.activeTool != SketchDrawTool::SelectAndDrag)
            {
                const auto& pl = sk->sketchPlane();
                QPointF curSp;
                if (renderCam.worldToScreen(pl.toWorld(pv.hoverUv), vpWidth, vpHeight, curSp, nullptr, m_homogeneousDepth))
                {
                    if (!pv.snapLabel.isEmpty())
                    {
                        pushCenteredPill(curSp + QPointF(26.0 * uiScale, -22.0 * uiScale),
                                         pv.snapLabel, 3);
                    }

                    QString hudBoxText;
                    if (pv.activeTool == SketchDrawTool::DrawCircle)
                    {
                        if (pv.stepIndex >= 1)
                        {
                            const double r = double((pv.hoverUv - pv.anchor0Uv).length());
                            const double d = 2.0 * r;
                            const QVector2D midUv = 0.5f * (pv.anchor0Uv + pv.hoverUv);
                            QPointF midSp;
                            if (renderCam.worldToScreen(pl.toWorld(midUv), vpWidth, vpHeight, midSp, nullptr, m_homogeneousDepth))
                            {
                                const QString liveDim = pv.circleInputAsDiameter
                                    ? QString::fromUtf8("\xC3\x98 %1 mm").arg(d, 0, 'f', 1)
                                    : QStringLiteral("R %1 mm").arg(r, 0, 'f', 1);
                                pushCenteredPill(midSp + QPointF(0.0, -14.0 * uiScale), liveDim, 4, true);
                            }
                            hudBoxText = pv.circleInputAsDiameter
                                ? QString::fromUtf8("\xC3\x98 直径: %1 mm  [R=%2 | Tab切半径]").arg(d, 0, 'f', 2).arg(r, 0, 'f', 2)
                                : QString::fromUtf8("R 半径: %1 mm  [\xC3\x98=%2 | Tab切直径]").arg(r, 0, 'f', 2).arg(d, 0, 'f', 2);
                        }
                        else if (pv.hasLockedPrimary && pv.lockedPrimaryMm > 0.1)
                        {
                            hudBoxText = pv.circleInputAsDiameter
                                ? QString::fromUtf8("点击放置圆: \xC3\x98 %1 mm · U=%2, V=%3")
                                    .arg(pv.lockedPrimaryMm, 0, 'f', 2).arg(pv.hoverUv.x(), 0, 'f', 1).arg(pv.hoverUv.y(), 0, 'f', 1)
                                : QStringLiteral("点击放置圆: R %1 mm · U=%2, V=%3")
                                    .arg(pv.lockedPrimaryMm, 0, 'f', 2).arg(pv.hoverUv.x(), 0, 'f', 1).arg(pv.hoverUv.y(), 0, 'f', 1);
                        }
                        else
                        {
                            hudBoxText = QStringLiteral("圆心 U: %1   V: %2 mm").arg(pv.hoverUv.x(), 0, 'f', 1).arg(pv.hoverUv.y(), 0, 'f', 1);
                        }
                    }
                    else if (pv.activeTool == SketchDrawTool::DrawRectangle || pv.activeTool == SketchDrawTool::DrawCenterRect)
                    {
                        if (pv.stepIndex >= 1)
                        {
                            const double mul = (pv.activeTool == SketchDrawTool::DrawCenterRect) ? 2.0 : 1.0;
                            const double w = mul * std::abs(double(pv.hoverUv.x() - pv.anchor0Uv.x()));
                            const double h = mul * std::abs(double(pv.hoverUv.y() - pv.anchor0Uv.y()));
                            const QVector2D topMid = (pv.activeTool == SketchDrawTool::DrawCenterRect)
                                ? QVector2D(pv.anchor0Uv.x(), pv.anchor0Uv.y() + float(0.5 * h))
                                : QVector2D(0.5f * (pv.anchor0Uv.x() + pv.hoverUv.x()), std::max(pv.anchor0Uv.y(), pv.hoverUv.y()));
                            const QVector2D rightMid = (pv.activeTool == SketchDrawTool::DrawCenterRect)
                                ? QVector2D(pv.anchor0Uv.x() + float(0.5 * w), pv.anchor0Uv.y())
                                : QVector2D(std::max(pv.anchor0Uv.x(), pv.hoverUv.x()), 0.5f * (pv.anchor0Uv.y() + pv.hoverUv.y()));
                            QPointF spW, spH;
                            if (renderCam.worldToScreen(pl.toWorld(topMid), vpWidth, vpHeight, spW, nullptr, m_homogeneousDepth))
                                pushCenteredPill(spW + QPointF(0.0, -15.0 * uiScale), QStringLiteral("W %1").arg(w, 0, 'f', 1), 4);
                            if (renderCam.worldToScreen(pl.toWorld(rightMid), vpWidth, vpHeight, spH, nullptr, m_homogeneousDepth))
                                pushCenteredPill(spH + QPointF(26.0 * uiScale, 0.0), QStringLiteral("H %1").arg(h, 0, 'f', 1), 4);
                            hudBoxText = QStringLiteral("宽 W: %1 mm   高 H: %2 mm").arg(w, 0, 'f', 2).arg(h, 0, 'f', 2);
                        }
                        else
                        {
                            hudBoxText = QStringLiteral("起点 U: %1   V: %2 mm").arg(pv.hoverUv.x(), 0, 'f', 1).arg(pv.hoverUv.y(), 0, 'f', 1);
                        }
                    }
                    else if (pv.activeTool == SketchDrawTool::DrawLine || pv.activeTool == SketchDrawTool::DrawProfile)
                    {
                        if (pv.stepIndex >= 1)
                        {
                            const QVector2D d = pv.hoverUv - pv.anchor0Uv;
                            const double len = double(d.length());
                            const double deg = std::atan2(double(d.y()), double(d.x())) * 180.0 / 3.14159265358979323846;
                            QPointF midSp;
                            if (renderCam.worldToScreen(pl.toWorld(0.5f * (pv.anchor0Uv + pv.hoverUv)), vpWidth, vpHeight, midSp, nullptr, m_homogeneousDepth))
                            {
                                QString tag = QStringLiteral("L %1").arg(len, 0, 'f', 1);
                                if (pv.orthoLockAxis == 0) tag += QStringLiteral(" [H]");
                                else if (pv.orthoLockAxis == 1) tag += QStringLiteral(" [V]");
                                pushCenteredPill(midSp + QPointF(0.0, -15.0 * uiScale), tag, 4);
                            }
                            hudBoxText = QStringLiteral("长度 L: %1 mm   ∠ %2°").arg(len, 0, 'f', 2).arg(deg, 0, 'f', 1);
                        }
                        else
                        {
                            hudBoxText = QStringLiteral("U: %1   V: %2 mm").arg(pv.hoverUv.x(), 0, 'f', 1).arg(pv.hoverUv.y(), 0, 'f', 1);
                        }
                    }
                    else if (pv.activeTool == SketchDrawTool::DrawCenterArc && pv.stepIndex >= 1)
                    {
                        const double r = (pv.stepIndex == 1)
                            ? double((pv.hoverUv - pv.anchor0Uv).length())
                            : double((pv.anchor1Uv - pv.anchor0Uv).length());
                        hudBoxText = QStringLiteral("圆弧半径 R: %1 mm").arg(r, 0, 'f', 2);
                    }
                    else if (pv.activeTool == SketchDrawTool::RapidDimension)
                    {
                        if (pv.pendingEntityA == 0)
                            hudBoxText = QStringLiteral("快速尺寸: 点击第 1 个图元或已有标尺");
                        else if (pv.pendingEntityB == 0)
                            hudBoxText = QStringLiteral("移动光标按象限放置尺寸，或点击第 2 个图元测间距/夹角");
                        else
                            hudBoxText = QStringLiteral("移动光标选择水平/竖直/对齐象限，左键点击放置尺寸");
                    }
                    else if (pv.activeTool == SketchDrawTool::MakeCorner)
                    {
                        hudBoxText = (pv.pendingEntityA == 0)
                            ? QStringLiteral("制作拐角: 点击第 1 条直线的保留侧")
                            : QStringLiteral("制作拐角: 点击第 2 条直线的保留侧求交成角");
                    }

                    if (!hudBoxText.isEmpty() && !pv.dynamicPopupActive)
                    {
                        const int padX = static_cast<int>(std::lround(10.0f * uiScale));
                        const int h = static_cast<int>(std::lround(25.0f * uiScale));
                        const int w = fmHud.horizontalAdvance(hudBoxText) + padX * 2;
                        int hx = static_cast<int>(std::lround(curSp.x() + 20.0 * uiScale));
                        int hy = static_cast<int>(std::lround(curSp.y() + 18.0 * uiScale));
                        hx = std::clamp(hx, 6, std::max(6, vpWidth - w - 6));
                        hy = std::clamp(hy, 6, std::max(6, vpHeight - h - 6));
                        items.push_back({QRect(hx, hy, w, h), hudBoxText, 5, false});
                    }
                }
            }
        }

        if (has3DPill && !pv.dynamicPopupActive)
        {
            const float len = std::max(fp.arrowLengthMm, worldPerPx * uiScale * 46.0f);
            const QVector3D tipW = fp.arrowOrigin + fp.arrowDirection.normalized() * len;
            QPointF tipSp;
            if (renderCam.worldToScreen(tipW, vpWidth, vpHeight, tipSp, nullptr, m_homogeneousDepth))
            {
                const int padX = static_cast<int>(std::lround(11.0f * uiScale));
                const int h = static_cast<int>(std::lround(26.0f * uiScale));
                const int w = fmDim.horizontalAdvance(fp.handleLabel) + padX * 2;
                int rx = static_cast<int>(std::lround(tipSp.x() + 16.0 * uiScale));
                int ry = static_cast<int>(std::lround(tipSp.y() - h - 8.0 * uiScale));
                rx = std::clamp(rx, 8, std::max(8, vpWidth - w - 8));
                ry = std::clamp(ry, 8, std::max(8, vpHeight - h - 8));
                items.push_back({QRect(rx, ry, w, h), fp.handleLabel, 6, fp.arrowHovered});
            }
        }

        // 防遮挡间隙/干涉引导线标注卡片（投影三维干涉中心至屏幕，自动侧移至空旷区域并用引导线指回）
        struct ClearanceCalloutDraw
        {
            bool active = false;
            QPointF anchorPx;
            QRect cardRect;
            QString title;
            QString subtitle;
            int severity = 0; // 0=安全绿, 1=预警橙, 2=干涉红
        } clrCallout;

        if (hasClearanceCallout)
        {
            const auto& co = selection.postState->clearanceOverlay;
            QPointF anchorSp;
            if (renderCam.worldToScreen(co.anchorWorld, vpWidth, vpHeight, anchorSp, nullptr, m_homogeneousDepth))
            {
                const int padX = static_cast<int>(std::lround(11.0f * uiScale));
                const int padY = static_cast<int>(std::lround(7.0f * uiScale));
                const int titleW = fmDim.horizontalAdvance(co.titleText);
                const int subW   = co.subtitleText.isEmpty() ? 0 : fmHud.horizontalAdvance(co.subtitleText);
                const int cardW  = std::max(titleW, subW) + padX * 2;
                const int lineH1 = static_cast<int>(std::lround(20.0f * uiScale));
                const int lineH2 = co.subtitleText.isEmpty() ? 0 : static_cast<int>(std::lround(17.0f * uiScale));
                const int cardH  = padY * 2 + lineH1 + lineH2;

                // 计算红框屏幕右边界或默认偏移量，避免卡片遮挡红框与冲突体
                int offsetX = static_cast<int>(std::lround(72.0f * uiScale));
                if (co.focusBounds.isValid())
                {
                    const QVector3D mn = co.focusBounds.minPt;
                    const QVector3D mx = co.focusBounds.maxPt;
                    double maxDx = 0.0;
                    for (int ci = 0; ci < 8; ++ci)
                    {
                        const QVector3D corner(
                            (ci & 1) ? mx.x() : mn.x(),
                            (ci & 2) ? mx.y() : mn.y(),
                            (ci & 4) ? mx.z() : mn.z());
                        QPointF csp;
                        if (renderCam.worldToScreen(corner, vpWidth, vpHeight, csp, nullptr, m_homogeneousDepth))
                            maxDx = std::max(maxDx, std::abs(csp.x() - anchorSp.x()));
                    }
                    offsetX = std::clamp(static_cast<int>(std::lround(maxDx + 28.0 * uiScale)),
                                         static_cast<int>(std::lround(54.0f * uiScale)),
                                         static_cast<int>(std::lround(240.0f * uiScale)));
                }

                const int margin = static_cast<int>(std::lround(12.0f * uiScale));
                int cx = static_cast<int>(std::lround(anchorSp.x())) + offsetX;
                if (cx + cardW > vpWidth - margin)
                    cx = static_cast<int>(std::lround(anchorSp.x())) - offsetX - cardW;
                cx = std::clamp(cx, margin, std::max(margin, vpWidth - cardW - margin));
                int cy = static_cast<int>(std::lround(anchorSp.y())) - cardH / 2 - static_cast<int>(std::lround(18.0f * uiScale));
                cy = std::clamp(cy, margin, std::max(margin, vpHeight - cardH - margin));

                clrCallout.active   = true;
                clrCallout.anchorPx = QPointF(std::clamp(anchorSp.x(), 4.0, double(vpWidth - 4)),
                                              std::clamp(anchorSp.y(), 4.0, double(vpHeight - 4)));
                clrCallout.cardRect = QRect(cx, cy, cardW, cardH);
                clrCallout.title    = co.titleText;
                clrCallout.subtitle = co.subtitleText;
                clrCallout.severity = co.isInterference ? 2 : (co.isWarning ? 1 : 0);
            }
        }

        // 结果读数走同一套纹理标注管线，离屏截图和双视口按各自相机重新投影。
        struct Leader { QPoint a,b,join; bool span,force,clipped; QPointF offset; };
        std::vector<Leader> leaders;
        QVector<MxRulerLayout::Graduation> rulerMarks;
        QFont measurementFont(uiFam);
        if(hasMeasurements) {
            measurementFont.setPixelSize(std::max(1,qRound(MxFunctions::UiMetrics::bodyFontSize()*uiScale)));
            const QFontMetrics metrics(measurementFont);
            const int gap=std::max(3,int(4*uiScale)),h=metrics.height()+2*gap;
            const int edge=std::max(8,int(10*uiScale));
            const int rail=std::min(int(vpWidth*.24),int(210*uiScale));
            const QRect safe(edge,edge,vpWidth-2*edge,vpHeight-2*edge);
            int nextY=edge;
            for(const auto& m:selection.postState->measurementLabels) {
                if(m.text.isEmpty()) continue;
                QPointF a,b;
                auto project=[&](const QVector3D& world,QPointF& pt) {
                    return renderCam.worldToScreen(world,vpWidth,vpHeight,pt,nullptr,m_homogeneousDepth)
                        && std::isfinite(pt.x()) && std::isfinite(pt.y())
                        && std::abs(pt.x())<1.e6 && std::abs(pt.y())<1.e6;
                };
                const bool visibleA=m.anchored && project(m.a,a) && safe.contains(a.toPoint());
                const bool visibleB=m.anchored && m.span && project(m.b,b) && safe.contains(b.toPoint());
                const bool anchor=visibleA || visibleB;
                const bool span=visibleA && visibleB && QLineF(a,b).length()>2.*uiScale;
                // 端点出界时只标在仍可见的一端，不能用截短的尺寸线暗示距离变小。
                if(!visibleA && visibleB)a=b;
                bool arrow=anchor && m.force && project(m.b,b),clipped=false;
                if(arrow) {
                    const auto delta=b-a;
                    const auto len=QLineF(a,b).length();
                    if(len<.0001)arrow=false;
                    else if(m.directionOnly)b=a+delta*(64.*uiScale/len);
                    if(arrow && !safe.contains(b.toPoint())) {
                        // 越界只裁切，不伪造比例。箭头尖端在视口外时只画杆。
                        clipped=true;
                        const auto v=b-a;
                        double t=1.;
                        if(v.x()!=0.)t=std::min(t,((v.x()>0?safe.right():safe.left())-a.x())/v.x());
                        if(v.y()!=0.)t=std::min(t,((v.y()>0?safe.bottom():safe.top())-a.y())/v.y());
                        b=a+v*std::max(0.,t);
                    }
                }
                if(!span && !arrow) b=a;
                QPoint pin=((a+b)*.5).toPoint();
                const auto name=m.text.left(m.text.size()-m.reading.size()).trimmed();
                const auto text=MxRulerLayout::caption(metrics,name,m.reading,std::min(safe.width()-4*gap,int(410*uiScale)));
                if(text.isEmpty())continue;
                const int w=std::min(safe.width(),metrics.horizontalAdvance(text)+4*gap);
                if(w<=0 || h>safe.height()) continue;
                int x=anchor ? pin.x()+edge*3 : std::max(edge,vpWidth-edge-w-rail);
                if(anchor && x+w>safe.right()) x=pin.x()-edge*3-w;
                x=std::clamp(x,edge,std::max(edge,safe.right()-w));
                int y=std::clamp(anchor?pin.y()-h-edge:nextY,edge,std::max(edge,safe.bottom()-h));
                QRect rect(x,y,w,h);
                auto fits=[&](const QRect& r) {
                    if(!safe.contains(r) || (clrCallout.active && clrCallout.cardRect.intersects(r))) return false;
                    for(const auto& e:items) if(e.rect.adjusted(-gap,-gap,gap,gap).intersects(r)) return false;
                    return true;
                };
                QPointF offset;
                if(span) {
                    const auto placed=MxRulerLayout::place(a,b,rect.size(),safe,uiScale,
                        [&](const QRectF& candidate){return fits(candidate.toRect());});
                    if(!placed.box.isEmpty()) {
                        rect=placed.box.toRect();
                        offset=placed.offset;
                    }
                }
                for(int k=1;k<=2*(safe.height()/h+1) && !fits(rect);++k)
                    rect.moveTop(y+(k%2?1:-1)*((k+1)/2)*(h+gap));
                if(!fits(rect)) continue;
                items.push_back({rect,text,7,m.force});
                if(span) {
                    rulerMarks+=MxRulerLayout::graduations(a,b,offset,m.rulerValue,uiScale,metrics,
                        [&](double t,QPointF& point){return project(m.a+(m.b-m.a)*float(t),point);});
                }
                if(anchor) leaders.push_back({a.toPoint(),b.toPoint(),rect.center(),span,arrow,clipped,offset});
                else nextY=rect.bottom()+gap+1;
            }
        }

        if (items.empty() && !hasBoxRect && !clrCallout.active)
            return false;

        QRect dirtyRect;
        if (!items.empty())
            dirtyRect = items.front().rect;
        else if (hasBoxRect)
            dirtyRect = boxRect;
        else
            dirtyRect = clrCallout.cardRect;
        for (std::size_t i = 1; i < items.size(); ++i)
            dirtyRect = dirtyRect.united(items[i].rect);
        if (hasBoxRect)
            dirtyRect = dirtyRect.united(boxRect);
        if (clrCallout.active)
        {
            dirtyRect = dirtyRect.united(clrCallout.cardRect);
            const int ar = static_cast<int>(std::lround(10.0f * uiScale));
            dirtyRect = dirtyRect.united(QRect(
                static_cast<int>(std::lround(clrCallout.anchorPx.x())) - ar,
                static_cast<int>(std::lround(clrCallout.anchorPx.y())) - ar,
                ar * 2, ar * 2));
        }
        for(const auto& line:leaders) {
            for(const auto point:{line.a,line.b}) {
                dirtyRect=dirtyRect.united(QRect(point,QSize(1,1)));
                const auto dim=point+line.offset.toPoint();
                const int d=int(17*uiScale);
                dirtyRect=dirtyRect.united(QRect(dim-QPoint(d,d),QSize(d*2+1,d*2+1)));
            }
        }
        for(const auto& tick:rulerMarks)if(!tick.box.isEmpty())dirtyRect=dirtyRect.united(tick.box.toAlignedRect());
        const int pad = static_cast<int>(std::lround(8.0f * uiScale));
        dirtyRect.adjust(-pad, -pad, pad, pad);
        dirtyRect = dirtyRect.intersected(QRect(0, 0, vpWidth, vpHeight));
        if (dirtyRect.width() < 4 || dirtyRect.height() < 4)
            return false;

        // 计算脏区与全部标注条目的 FNV-1a 64-bit 哈希，静止帧 0 重绘零上传！
        uint64_t h64 = 14695981039346656037ull;
        auto mixPod = [&](const void* ptr, std::size_t len) {
            const auto* b = static_cast<const uint8_t*>(ptr);
            for (std::size_t k = 0; k < len; ++k)
            {
                h64 ^= static_cast<uint64_t>(b[k]);
                h64 *= 1099511628211ull;
            }
        };
        mixPod(&darkTheme, sizeof(darkTheme));
        mixPod(&uiScale, sizeof(uiScale));
        const int dr[4] = {dirtyRect.x(), dirtyRect.y(), dirtyRect.width(), dirtyRect.height()};
        mixPod(dr, sizeof(dr));
        const int br[6] = {
            hasBoxRect ? 1 : 0,
            boxRect.x(), boxRect.y(), boxRect.width(), boxRect.height(),
            (selection.boxSelectRemoveMode ? 2 : 0) | (selection.boxSelectCrossingMode ? 1 : 0)
        };
        mixPod(br, sizeof(br));
        const int cr[8] = {
            clrCallout.active ? 1 : 0,
            clrCallout.severity,
            clrCallout.cardRect.x(), clrCallout.cardRect.y(), clrCallout.cardRect.width(), clrCallout.cardRect.height(),
            static_cast<int>(std::lround(clrCallout.anchorPx.x())),
            static_cast<int>(std::lround(clrCallout.anchorPx.y()))
        };
        mixPod(cr, sizeof(cr));
        if (clrCallout.active)
        {
            mixPod(clrCallout.title.constData(), static_cast<std::size_t>(clrCallout.title.size()) * sizeof(QChar));
            mixPod(clrCallout.subtitle.constData(), static_cast<std::size_t>(clrCallout.subtitle.size()) * sizeof(QChar));
        }
        for (const auto& it : items)
        {
            const int ir[6] = {it.rect.x(), it.rect.y(), it.rect.width(), it.rect.height(), it.style, it.highlighted ? 1 : 0};
            mixPod(ir, sizeof(ir));
            mixPod(it.text.constData(), static_cast<std::size_t>(it.text.size()) * sizeof(QChar));
        }

        for(const auto& line:leaders) {
            const int ends[]={line.a.x(),line.a.y(),line.b.x(),line.b.y(),line.join.x(),line.join.y(),line.span?1:0,line.force?1:0,line.clipped?1:0,int(line.offset.x()*100),int(line.offset.y()*100)};
            mixPod(ends,sizeof(ends));
        }
        if(hasMeasurements) {
            const auto px=measurementFont.pixelSize();
            mixPod(&px,sizeof(px));
            for(const auto& tick:rulerMarks) {
                const auto& l=tick.mark;
                const double xy[]={l.x1(),l.y1(),l.x2(),l.y2(),tick.box.x(),tick.box.y()};
                mixPod(xy,sizeof(xy));
                mixPod(tick.number.constData(),size_t(tick.number.size())*sizeof(QChar));
            }
        }
        if (bgfx::isValid(m_canvasAnnotTex) && m_canvasAnnotHash == h64 && m_canvasAnnotRect == dirtyRect)
            return true;

        QImage rgba(dirtyRect.width(), dirtyRect.height(), QImage::Format_RGBA8888);
        rgba.fill(Qt::transparent);

        {
            QPainter p(&rgba);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);
            p.translate(-dirtyRect.left(), -dirtyRect.top());

            const qreal rDim   = 5.0 * uiScale;
            const qreal rBadge = 4.0 * uiScale;

            p.save();
            for(const auto& line:leaders) {
                const QColor ink=line.force?(darkTheme?QColor(255,181,87):QColor(188,72,12))
                                           :(darkTheme?QColor(69,206,249):QColor(1,110,160));
                const double radius=2.3*uiScale;
                const auto a=QPointF(line.a)+line.offset,b=QPointF(line.b)+line.offset;
                const auto len=QLineF(a,b).length();
                const QColor halo=darkTheme?QColor(12,28,36,200):QColor(255,255,255,220);
                p.setPen(QPen(halo,3.4*uiScale));
                p.drawLine((a+b)*.5,QPointF(line.join));
                if(line.span || line.force) {
                    p.drawLine(a,b);
                    if(!line.offset.isNull()) {
                        p.drawLine(QPointF(line.a),a);
                        p.drawLine(QPointF(line.b),b);
                    }
                }
                p.setBrush(ink);
                p.setPen(QPen(ink,1.2*uiScale));
                p.drawLine((a+b)*.5,QPointF(line.join));
                if(line.force && len>1.*uiScale) {
                    const auto u=(b-a)/len;
                    const QPointF n(-u.y(),u.x());
                    const auto size=std::min<double>(10.*uiScale,.6*len);
                    p.drawEllipse(a,radius,radius);
                    p.setPen(QPen(ink,2.4*uiScale,Qt::SolidLine,Qt::FlatCap));
                    p.drawLine(a,line.clipped?b:b-u*(size*.65));
                    if(!line.clipped) {
                        p.setPen(Qt::NoPen);
                        QPolygonF arrow;
                        arrow<<b<<b-u*size+n*(.42*size)<<b-u*size-n*(.42*size);
                        p.drawPolygon(arrow);
                    }
                } else if(line.span && len>2.*uiScale) {
                    const auto u=(b-a)/len;
                    const QPointF n(-u.y(),u.x());
                    const bool outside=len<28.*uiScale;
                    const double size=7.5*uiScale;
                    for(int k=0;k<2;++k) {
                        const QPointF foot=k?b:a;
                        const QPointF dir=u*((k?-1.:1.)*(outside?-1.:1.));
                        if(!line.offset.isNull()) {
                            const auto v=line.offset/34.;
                            const auto anchor=k?line.b:line.a;
                            p.setPen(QPen(ink,.9*uiScale));
                            p.drawLine(QPointF(anchor)+v*3,foot+v*5);
                            p.drawEllipse(QPointF(anchor),radius,radius);
                        }
                        p.setPen(Qt::NoPen);
                        QPolygonF arrow;
                        arrow<<foot<<foot+dir*size+n*(.32*size)<<foot+dir*size-n*(.32*size);
                        p.drawPolygon(arrow);
                    }
                    p.setPen(QPen(halo,3.3*uiScale));
                    if(outside) {
                        p.drawLine(a-u*(size*1.7),a-u*size);
                        p.drawLine(b+u*size,b+u*(size*1.7));
                    }
                    p.setPen(QPen(ink,1.5*uiScale));
                    p.drawLine(outside?a-u*(size*1.7):a, outside?b+u*(size*1.7):b);
                } else {
                    p.drawEllipse(QPointF(line.a),radius,radius);
                }
            }
            if(!rulerMarks.isEmpty()) {
                const auto ink=darkTheme?QColor(69,206,249):QColor(1,110,160);
                const auto halo=darkTheme?QColor(12,28,36,220):QColor(255,255,255,226);
                p.setFont(measurementFont);
                QVector<QRectF> numbers;
                for(const auto& tick:rulerMarks) {
                    p.setPen(QPen(halo,3.*uiScale));
                    p.drawLine(tick.mark);
                    p.setPen(QPen(ink,1.2*uiScale));
                    p.drawLine(tick.mark);
                    if(tick.number.isEmpty() || !dirtyRect.contains(tick.box.toAlignedRect()))continue;
                    if(std::any_of(items.begin(),items.end(),[&](const auto& entry){return tick.box.intersects(entry.rect);}) ||
                       std::any_of(numbers.begin(),numbers.end(),[&](const auto& box){return tick.box.intersects(box);}))continue;
                    numbers.append(tick.box);
                    p.fillRect(tick.box,halo);
                    p.drawText(tick.box,Qt::AlignCenter,tick.number);
                }
            }
            p.restore();
            for (const auto& it : items)
            {
                const QRectF rf(it.rect);
                QColor bg, border, fg;
                Qt::PenStyle penStyle = Qt::SolidLine;
                qreal penW = 1.4 * uiScale;

                switch (it.style)
                {
                case 7: // 运动测量读数，使用参数面板正文字体。
                    bg=darkTheme?QColor(15,23,42,242):QColor(255,255,255,246);
                    border=it.highlighted?(darkTheme?QColor(255,181,87):QColor(188,72,12)):
                                           (darkTheme?QColor(69,206,249):QColor(1,110,160));
                    fg=darkTheme?QColor(240,249,255):(it.highlighted?QColor(151,61,13):QColor(12,74,110));
                    penW=uiScale;
                    p.setFont(measurementFont);
                    break;
                case 0: // 用户锁定硬驱动尺寸（工业高对比钴蓝胶丸）
                    bg     = darkTheme ? QColor(15, 23, 42, 242)   : QColor(255, 255, 255, 246);
                    border = darkTheme ? QColor(56, 189, 248, 245) : QColor(2, 132, 199, 240);
                    fg     = darkTheme ? QColor(240, 249, 255)     : QColor(12, 74, 110);
                    penW   = 1.6 * uiScale;
                    p.setFont(dimFont);
                    break;
                case 1: // 自动生成的连续参考尺寸（采用工业青灰钢蓝虚线框，去除紫罗兰 AI 配色）
                    bg     = darkTheme ? QColor(30, 41, 59, 232)    : QColor(248, 250, 252, 242);
                    border = darkTheme ? QColor(125, 211, 252, 210) : QColor(71, 85, 105, 205);
                    fg     = darkTheme ? QColor(226, 232, 240)      : QColor(51, 65, 85);
                    penStyle = Qt::DashLine;
                    penW   = 1.3 * uiScale;
                    p.setFont(dimFont);
                    break;
                case 2: // 几何约束关系徽标 (H / V / T / ⊥ / ∥ / ◎ / =)
                    bg     = darkTheme ? QColor(12, 74, 110, 230)  : QColor(224, 242, 254, 238);
                    border = darkTheme ? QColor(56, 189, 248, 210) : QColor(2, 132, 199, 205);
                    fg     = darkTheme ? QColor(224, 242, 254)     : QColor(3, 105, 161);
                    penW   = 1.15 * uiScale;
                    p.setFont(badgeFont);
                    break;
                case 3: // 智能特征点捕捉提示
                    bg     = darkTheme ? QColor(69, 26, 3, 236)    : QColor(254, 243, 199, 245);
                    border = QColor(245, 158, 11, 235);
                    fg     = darkTheme ? QColor(253, 230, 138)     : QColor(146, 64, 14);
                    p.setFont(hudFont);
                    break;
                case 4: // 橡皮筋实时尺寸胶丸
                    bg     = darkTheme ? QColor(6, 78, 59, 236)    : QColor(236, 253, 245, 246);
                    border = darkTheme ? QColor(52, 211, 153, 238) : QColor(5, 150, 105, 232);
                    fg     = darkTheme ? QColor(209, 250, 229)     : QColor(6, 95, 70);
                    penW   = 1.5 * uiScale;
                    p.setFont(dimFont);
                    break;
                case 5: // 光标实时动态输入读数框
                    bg     = darkTheme ? QColor(15, 23, 42, 238)   : QColor(255, 255, 255, 244);
                    border = darkTheme ? QColor(56, 189, 248, 230) : QColor(14, 116, 144, 220);
                    fg     = darkTheme ? QColor(226, 232, 240)     : QColor(15, 23, 42);
                    penW   = 1.4 * uiScale;
                    p.setFont(hudFont);
                    break;
                default: // 6: 三维特征圆锥手柄旁实时数值胶丸
                    bg     = darkTheme ? QColor(15, 23, 42, 244)   : QColor(255, 255, 255, 248);
                    border = it.highlighted ? QColor(245, 158, 11, 255)
                                            : (darkTheme ? QColor(45, 212, 191, 245) : QColor(13, 148, 136, 240));
                    fg     = darkTheme ? QColor(240, 253, 250)     : QColor(19, 78, 74);
                    penW   = (it.highlighted ? 2.1 : 1.6) * uiScale;
                    p.setFont(dimFont);
                    break;
                }

                QPainterPath path;
                path.addRoundedRect(rf.adjusted(0.5, 0.5, -0.5, -0.5), (it.style == 2) ? rBadge : rDim, (it.style == 2) ? rBadge : rDim);
                p.fillPath(path, bg);
                QPen pen(border, penW, penStyle);
                p.setPen(pen);
                p.drawPath(path);
                p.setPen(fg);
                p.drawText(rf, Qt::AlignCenter, it.text);
            }

            if (clrCallout.active)
            {
                const QColor accent = (clrCallout.severity == 2)
                    ? QColor(220, 32, 46, 248)
                    : ((clrCallout.severity == 1) ? QColor(224, 132, 16, 248) : QColor(36, 138, 86, 245));
                const QColor cardBg = darkTheme
                    ? QColor(18, 26, 38, 236)
                    : ((clrCallout.severity == 2) ? QColor(255, 245, 246, 244)
                                                  : ((clrCallout.severity == 1) ? QColor(255, 250, 240, 244) : QColor(244, 252, 247, 244)));
                const QColor subFg = darkTheme ? QColor(203, 213, 225, 240) : QColor(56, 66, 80, 245);

                const QRectF crf(clrCallout.cardRect);
                const bool cardOnRight = (crf.center().x() >= clrCallout.anchorPx.x());
                const QPointF attachPt(cardOnRight ? crf.left() : crf.right(), crf.center().y());

                // 细引导线与干涉中心锚点圆（高对比白外圈）
                p.setPen(QPen(accent, std::max(1.8, 2.0 * double(uiScale)), Qt::SolidLine, Qt::RoundCap));
                p.drawLine(clrCallout.anchorPx, attachPt);
                const qreal dotR = 4.2 * uiScale;
                p.setBrush(accent);
                p.setPen(QPen(QColor(255, 255, 255, 245), std::max(1.4, 1.5 * double(uiScale))));
                p.drawEllipse(clrCallout.anchorPx, dotR, dotR);

                QPainterPath cp;
                cp.addRoundedRect(crf.adjusted(0.5, 0.5, -0.5, -0.5), 5.0 * uiScale, 5.0 * uiScale);
                p.fillPath(cp, cardBg);
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(accent, std::max(1.5, 1.6 * double(uiScale))));
                p.drawPath(cp);

                const int padX = static_cast<int>(std::lround(11.0f * uiScale));
                const int padY = static_cast<int>(std::lround(7.0f * uiScale));
                const int lineH1 = static_cast<int>(std::lround(20.0f * uiScale));
                p.setFont(dimFont);
                p.setPen(accent);
                p.drawText(QRect(clrCallout.cardRect.left() + padX, clrCallout.cardRect.top() + padY,
                                 clrCallout.cardRect.width() - padX * 2, lineH1),
                           Qt::AlignLeft | Qt::AlignVCenter, clrCallout.title);
                if (!clrCallout.subtitle.isEmpty())
                {
                    p.setFont(hudFont);
                    p.setPen(subFg);
                    p.drawText(QRect(clrCallout.cardRect.left() + padX, clrCallout.cardRect.top() + padY + lineH1,
                                     clrCallout.cardRect.width() - padX * 2,
                                     clrCallout.cardRect.height() - padY * 2 - lineH1),
                               Qt::AlignLeft | Qt::AlignVCenter, clrCallout.subtitle);
                }
            }

            if (hasBoxRect)
            {
                const QRectF bf = QRectF(boxRect).adjusted(0.75, 0.75, -0.75, -0.75);
                const QColor boxFill = selection.boxSelectRemoveMode
                    ? QColor(220, 38, 38, 34)
                    : (selection.boxSelectCrossingMode ? QColor(5, 150, 105, 34) : QColor(24, 144, 255, 36));
                const QColor boxBorder = selection.boxSelectRemoveMode
                    ? QColor(220, 38, 38, 238)
                    : (selection.boxSelectCrossingMode ? QColor(16, 185, 129, 238) : QColor(24, 144, 255, 242));
                p.fillRect(bf, boxFill);
                QPen boxPen(boxBorder, std::max(1.5, 1.5 * double(uiScale)),
                            (selection.boxSelectRemoveMode || selection.boxSelectCrossingMode) ? Qt::DashLine : Qt::SolidLine);
                p.setPen(boxPen);
                p.drawRect(bf);
            }
        }

        if (bgfx::isValid(m_canvasAnnotTex))
        {
            bgfx::destroy(m_canvasAnnotTex);
            m_canvasAnnotTex = BGFX_INVALID_HANDLE;
        }
        m_canvasAnnotRect = dirtyRect;
        m_canvasAnnotHash = h64;

        const uint32_t byteSize = static_cast<uint32_t>(rgba.width() * rgba.height() * 4);
        const bgfx::Memory* mem = bgfx::alloc(byteSize);
        for (int y = 0; y < rgba.height(); ++y)
        {
            std::memcpy(mem->data + static_cast<std::size_t>(y * rgba.width() * 4),
                        rgba.constScanLine(y),
                        static_cast<std::size_t>(rgba.width() * 4));
        }
        m_canvasAnnotTex = bgfx::createTexture2D(
            static_cast<uint16_t>(rgba.width()),
            static_cast<uint16_t>(rgba.height()),
            false, 1,
            bgfx::TextureFormat::RGBA8,
            BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP,
            mem);
        return bgfx::isValid(m_canvasAnnotTex);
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
        for (auto& kv : m_femProtoCache)
        {
            if (bgfx::isValid(kv.second.solidVb)) bgfx::destroy(kv.second.solidVb);
            if (bgfx::isValid(kv.second.solidIb)) bgfx::destroy(kv.second.solidIb);
            if (bgfx::isValid(kv.second.wireVb))  bgfx::destroy(kv.second.wireVb);
            if (bgfx::isValid(kv.second.wireIb))  bgfx::destroy(kv.second.wireIb);
        }
        m_femProtoCache.clear();
        m_cachedDocRevision = 0;
        m_cachedDocPtr = nullptr;
        m_cachedPickHash = 0;
    }

    void MxBgfxContext::syncDocumentGpuCache(const MxGeo::MxAssemblyDocument& doc)
    {
        if (!m_initialized)
            return;
        if (m_cachedDocPtr == &doc && m_cachedDocRevision == doc.revision())
            return;

        if (m_cachedDocPtr != &doc)
            clearProtoGpuCache();

        m_cachedDocPtr = &doc;
        m_cachedDocRevision = doc.revision();
        m_cachedPickHash = 0;

        // 增量清理已变动或删除的原型 GPU 缓冲，未改动原型零拷贝直接复用既有 VB/IB！
        std::unordered_map<uint32_t, const MxGeo::PartPrototype*> liveProtos;
        liveProtos.reserve(doc.prototypes().size());
        for (const MxGeo::PartPrototype& proto : doc.prototypes())
            liveProtos[proto.protoId] = &proto;

        for (auto it = m_protoCache.begin(); it != m_protoCache.end(); )
        {
            auto fit = liveProtos.find(it->first);
            const void* curShapeId = (fit != liveProtos.end() && !fit->second->shape.IsNull())
                ? static_cast<const void*>(fit->second->shape.TShape().get())
                : nullptr;
            const uint32_t curDefRgba = (fit != liveProtos.end()) ? fit->second->defaultColor.rgba() : 0u;
            const uint32_t curSampleAbgr = (fit != liveProtos.end() && !fit->second->triVertices.empty())
                ? fit->second->triVertices.front().abgr
                : 0u;
            const bool unchanged = (fit != liveProtos.end())
                && (it->second.shapeIdentity    == curShapeId)
                && (it->second.triVertCount     == fit->second->triVertices.size())
                && (it->second.edgeVertCount    == fit->second->edgeVertices.size())
                && (it->second.defaultColorRgba == curDefRgba)
                && (it->second.sampleVertexAbgr == curSampleAbgr);
            if (!unchanged)
            {
                if (bgfx::isValid(it->second.solidVb)) bgfx::destroy(it->second.solidVb);
                if (bgfx::isValid(it->second.solidIb)) bgfx::destroy(it->second.solidIb);
                if (bgfx::isValid(it->second.edgeVb))  bgfx::destroy(it->second.edgeVb);
                if (bgfx::isValid(it->second.edgeIb))  bgfx::destroy(it->second.edgeIb);
                it = m_protoCache.erase(it);
            }
            else
            {
                ++it;
            }
        }

        for (const MxGeo::PartPrototype& proto : doc.prototypes())
        {
            if (m_protoCache.find(proto.protoId) != m_protoCache.end())
                continue;

            ProtoGpuCache gpu;
            gpu.shapeIdentity    = proto.shape.IsNull() ? nullptr : static_cast<const void*>(proto.shape.TShape().get());
            gpu.triVertCount     = proto.triVertices.size();
            gpu.edgeVertCount    = proto.edgeVertices.size();
            gpu.defaultColorRgba = proto.defaultColor.rgba();
            gpu.sampleVertexAbgr = proto.triVertices.empty() ? 0u : proto.triVertices.front().abgr;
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

        if (!m_renderingFrame)
            requestFrame();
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

        // 动态拟合当前可见场景（含多体动画位移、柔性体变形云图与基准网格）包围盒，
        // 生成紧致 [zNear, zFar] 投影深度切片，并计算像素级世界空间自适应微深度偏移，
        // 彻底消除模型缩小时远距深度精度坍塌及背面/内腔边线穿透显示！
        const MxGeo::BBox3D modelOnlyBounds = doc.computeSceneWorldBounds(settings.explosionFactor);
        MxGeo::BBox3D clipBounds = modelOnlyBounds;
        for (const auto& s : selection.modelSymbols)
            if (!selection.symbolPreviewed(s)) clipBounds.expandBox(s.bounds, s.pose);
        if (selection.postState && (selection.postState->postAnimationActive || !selection.postState->deformedFlexBatches.empty()))
        {
            if (modelOnlyBounds.isValid())
            {
                const float animPad = std::max(modelOnlyBounds.diagonal() * 0.65f, 80.0f);
                clipBounds.expand(modelOnlyBounds.minPt - QVector3D(animPad, animPad, animPad));
                clipBounds.expand(modelOnlyBounds.maxPt + QVector3D(animPad, animPad, animPad));
            }
            for (const auto& fb : selection.postState->deformedFlexBatches)
            {
                const std::size_t step = std::max<std::size_t>(1, fb.solidTris.size() / 48);
                for (std::size_t vi = 0; vi < fb.solidTris.size(); vi += step)
                {
                    const auto& v = fb.solidTris[vi];
                    clipBounds.expand(QVector3D(v.px, v.py, v.pz));
                }
            }
        }
        if (settings.showGroundGrid)
        {
            const float gridZ = modelOnlyBounds.isValid() ? (modelOnlyBounds.minPt.z() - 2.0f) : -30.0f;
            clipBounds.expand(QVector3D(-165.0f, -165.0f, gridZ - 2.0f));
            clipBounds.expand(QVector3D( 165.0f,  165.0f, gridZ + 48.0f));
        }
        // 将活动二维/三维草图平面、草图图元及测距/三维操纵器同步纳入动态远近裁剪区间，确保空装配或偏移平面草图绝不被裁剪
        if (selection.activeSketch && selection.activeSketch->isActiveInViewport())
        {
            const auto* sk = selection.activeSketch;
            if (!sk->is3DSketch())
            {
                const auto& pl = sk->sketchPlane();
                clipBounds.expand(pl.toWorld(QVector2D(-160.0f, -160.0f)) - pl.normal * 15.0f);
                clipBounds.expand(pl.toWorld(QVector2D( 160.0f,  160.0f)) + pl.normal * 15.0f);
                for (const auto& e : sk->solver().entities())
                {
                    if (e.kind == MxGcs::SketchEntityKind::Point2D)
                        clipBounds.expand(pl.toWorld(sk->solver().getPoint2D(e.id)));
                    else if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
                    {
                        const QVector2D c = sk->solver().getPoint2D(e.subEntities[0]);
                        const float r = static_cast<float>(sk->solver().getCircleRadius(e.id));
                        clipBounds.expand(pl.toWorld(c - QVector2D(r, r)));
                        clipBounds.expand(pl.toWorld(c + QVector2D(r, r)));
                    }
                }
            }
            else
            {
                clipBounds.expand(QVector3D(-120.0f, -120.0f, -120.0f));
                clipBounds.expand(QVector3D( 120.0f,  120.0f,  120.0f));
                for (const auto& e : sk->solver().entities())
                {
                    if (e.kind == MxGcs::SketchEntityKind::Point3D)
                        clipBounds.expand(sk->solver().getPoint3D(e.id));
                }
            }
        }
        if (selection.allSketches)
        {
            for (const auto& skPtr : *selection.allSketches)
            {
                if (skPtr && !skPtr->isActiveInViewport() && skPtr->isVisible())
                {
                    const MxGeo::BBox3D skBox = skPtr->computeWorldBounds();
                    if (skBox.isValid())
                        clipBounds.expandBox(skBox, QMatrix4x4());
                }
            }
        }
        if (selection.activeMeasurement.valid)
        {
            clipBounds.expand(selection.activeMeasurement.worldPointA);
            clipBounds.expand(selection.activeMeasurement.worldPointB);
        }
        if(m_surfaceSource.expired() && bgfx::isValid(m_previewVb))clearPreviewSurface();
        if(selection.featurePreview.active && selection.featurePreview.indexedSurface) {
            clipBounds.expand(selection.featurePreview.indexedSurface->minimum);
            clipBounds.expand(selection.featurePreview.indexedSurface->maximum);
        }
        if (selection.featurePreview.active && !selection.featurePreview.solidTris.empty())
        {
            const std::size_t step = std::max<std::size_t>(1, selection.featurePreview.solidTris.size() / 48);
            for (std::size_t vi = 0; vi < selection.featurePreview.solidTris.size(); vi += step)
            {
                const auto& v = selection.featurePreview.solidTris[vi];
                clipBounds.expand(QVector3D(v.px, v.py, v.pz));
            }
        }
        // 将多体三维符号（运动副/弹簧/力箭头/重力球/轨迹）、基准平面/轴、临时参考标记与操纵器同步纳入裁剪包络
        if (selection.postState)
        {
            const auto& ps = *selection.postState;
            if (ps.showMultibodySymbols)
            {
                for (const auto& jg : ps.jointGlyphs)
                {
                    const float r = std::max(jg.scaleMm * 1.6f, 2.0f);
                    const QVector3D rv(r, r, r);
                    clipBounds.expand(jg.originWorld - rv);
                    clipBounds.expand(jg.originWorld + rv);
                }
                for (const auto& sp : ps.springs)
                {
                    clipBounds.expand(sp.endAWorld);
                    clipBounds.expand(sp.endBWorld);
                }
                for (const auto& sg : ps.spanGlyphs)
                {
                    clipBounds.expand(sg.pointAWorld);
                    clipBounds.expand(sg.pointBWorld);
                }
                for (const auto& fv : ps.forceVectors)
                {
                    const float len = std::max(fv.lengthMm * 1.4f, 4.0f);
                    clipBounds.expand(fv.originWorld - fv.directionWorld * (len * 0.35f));
                    clipBounds.expand(fv.originWorld + fv.directionWorld * len);
                }
            }
            for (const auto& tr : ps.trajectories)
            {
                const std::size_t stride = std::max<std::size_t>(1, tr.points.size() / 64);
                for (std::size_t ti = 0; ti < tr.points.size(); ti += stride)
                    clipBounds.expand(tr.points[ti]);
            }
        }
        for (const auto& d : doc.datums())
        {
            if (!d.visible)
                continue;
            const float r = std::max({d.halfWidthMm, d.halfHeightMm, 24.0f});
            const QVector3D rv(r, r, r);
            clipBounds.expand(d.originWorld - rv);
            clipBounds.expand(d.originWorld + rv);
        }
        for (const auto& pm : selection.transientPointMarkers)
            clipBounds.expand(pm.worldPos);
        if (selection.hasActivePickerPoint)
            clipBounds.expand(selection.activePickerPointWorld);
        for (const auto& dm : selection.transientDirectionMarkers)
        {
            clipBounds.expand(dm.worldStart);
            clipBounds.expand(dm.worldEnd);
        }
        if ((settings.rotationCenterMode == RotationCenterMode::CustomCenter && settings.hasCustomRotationCenter)
            || settings.orbitPivotIndicatorActive)
        {
            const QVector3D piv = (settings.rotationCenterMode == RotationCenterMode::CustomCenter && settings.hasCustomRotationCenter)
                ? settings.customRotationCenterWorld
                : settings.activeOrbitPivotWorld;
            if (!clipBounds.isValid() ||
                (piv - clipBounds.center()).length() <= std::max(clipBounds.diagonal() * 2.5f, 500.0f))
            {
                clipBounds.expand(piv);
            }
        }
        if (selection.transformGizmo && selection.transformGizmo->isEnabled() && selection.transformGizmo->targetNodeId() != 0)
        {
            const float gs = selection.transformGizmo->computeWorldScale(camera, targets.height) * 1.5f;
            const QVector3D p = selection.transformGizmo->pivotWorld();
            clipBounds.expand(p - QVector3D(gs, gs, gs));
            clipBounds.expand(p + QVector3D(gs, gs, gs));
        }

        MxCamera renderCam = camera;
        if (clipBounds.isValid())
            renderCam.updateSceneBounds(clipBounds);

        const QMatrix4x4 viewMtx = renderCam.viewMatrix();
        const QMatrix4x4 projMtx = renderCam.projectionMatrix(targets.width, targets.height, m_homogeneousDepth);
        const QVector3D eyePos = renderCam.eyePosition();

        float zNear = 0.5f, zFar = 1000.0f;
        renderCam.computeClipPlanes(zNear, zFar);
        const float depthSlab   = std::max(zFar - zNear, 1.0f);
        const float worldPerPx  = std::max(renderCam.worldUnitsPerPixel(targets.height), 1.0e-5f);
        const float modelRadius = modelOnlyBounds.isValid()
            ? std::max(modelOnlyBounds.diagonal() * 0.5f, 1.0f)
            : (clipBounds.isValid() ? std::max(clipBounds.diagonal() * 0.5f, 10.0f)
                                    : std::max(camera.sceneRadius(), 10.0f));
        // 正交投影下光线严格平行：将着色观察源点沿视线反向远置，消除平面顶盖上的伪锥形高光畸变
        const QVector3D shaderEyePos = renderCam.isOrthographic()
            ? (renderCam.target() - renderCam.forwardDir() * std::max(renderCam.effectiveEyeDistance() * 8.0f, modelRadius * 24.0f))
            : eyePos;
        const float modelScreenDiamPx = (2.0f * modelRadius) / worldPerPx;

        const float refEyeZ = std::clamp(renderCam.effectiveEyeDistance(), std::max(zNear, 0.01f), std::max(zFar, 1.0f));
        const float ndcPerWorldUnit = renderCam.isOrthographic()
            ? (1.0f / depthSlab)
            : ((zFar / depthSlab) * (zNear / std::max(refEyeZ * refEyeZ, 1.0e-4f)));
        const float homScale = m_homogeneousDepth ? 2.0f : 1.0f;

        // 世界空间最大微拉近严格限制在 min(0.03 * 像素尺寸, 0.00025 * 模型半径) 以内（微米级，绝不穿透任何薄壁）
        const float maxWorldPull       = std::min(0.03f * worldPerPx, modelRadius * 0.00025f);
        const float zoomTighten        = std::clamp(modelScreenDiamPx / 220.0f, 0.12f, 1.0f);
        const float safeClipBias       = std::clamp(maxWorldPull * ndcPerWorldUnit * homScale, 1.8e-6f, 2.4e-5f) * zoomTighten;
        // 缩小视图时保持几何特征边高清晰实色度（最低保留 0.78，杜绝缩小后线条发虚发淡）
        const float zoomEdgeAlphaScale = std::clamp((modelScreenDiamPx - 12.0f) / 44.0f, 0.78f, 1.0f);
        const float zeroEdgeOffset[4]  = {0.0f, 0.0f, 0.0f, 0.0f};
        const float ndcPerPxX          = 2.0f / static_cast<float>(std::max<int>(targets.width, 1));
        const float ndcPerPxY          = 2.0f / static_cast<float>(std::max<int>(targets.height, 1));
        const float edgeDprScale       = std::clamp(static_cast<float>(targets.height) / 1080.0f, 1.0f, 2.0f);
        const float edgeZoomSpreadKeep = std::clamp((modelScreenDiamPx - 16.0f) / 48.0f, 0.60f, 1.0f);
        const float cadEdgeHalfSpreadPx = 0.48f * edgeDprScale * edgeZoomSpreadKeep;

        const bgfx::ViewId vOpaque   = baseViewId;
        const bgfx::ViewId vEdges    = static_cast<bgfx::ViewId>(baseViewId + 1);
        const bgfx::ViewId vOitAccum = static_cast<bgfx::ViewId>(baseViewId + 2);
        const bgfx::ViewId vOitComp  = static_cast<bgfx::ViewId>(baseViewId + 3);
        const bgfx::ViewId vGizmo       = static_cast<bgfx::ViewId>(baseViewId + 4);
        const bgfx::ViewId vViewCube    = static_cast<bgfx::ViewId>(baseViewId + 5);
        const bgfx::ViewId vTriad       = static_cast<bgfx::ViewId>(baseViewId + 6);
        const bgfx::ViewId vHudLegend   = static_cast<bgfx::ViewId>(baseViewId + 7);
        const bgfx::ViewId vCanvasAnnot = static_cast<bgfx::ViewId>(baseViewId + 8);

        // 浅色视口与 MxMotion 的默认背景一致。深色和护眼主题仍使用各自的调色板。
        float skyTop[4]    = {229.f/255.f, 236.f/255.f, 240.f/255.f, 1.0f};
        float skyBottom[4] = {229.f/255.f, 236.f/255.f, 240.f/255.f, 1.0f};
        uint32_t edgeLineRgb[3] = {22, 32, 46};
        float edgeAlpha = 0.90f;
        const auto curTheme = MxFunctions::UiPalette::theme();
        if (curTheme == MxFunctions::UiPalette::Theme::Dark)
        {
            skyTop[0] = 0.094f; skyTop[1] = 0.129f; skyTop[2] = 0.176f;
            skyBottom[0] = 0.145f; skyBottom[1] = 0.192f; skyBottom[2] = 0.255f;
            edgeLineRgb[0] = 10; edgeLineRgb[1] = 16; edgeLineRgb[2] = 26;
            edgeAlpha = 0.92f;
        }
        else if (curTheme == MxFunctions::UiPalette::Theme::EyeCare)
        {
            skyTop[0] = 0.816f; skyTop[1] = 0.894f; skyTop[2] = 0.804f;
            skyBottom[0] = 0.925f; skyBottom[1] = 0.961f; skyBottom[2] = 0.918f;
            edgeLineRgb[0] = 24; edgeLineRgb[1] = 40; edgeLineRgb[2] = 30;
            edgeAlpha = 0.88f;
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
        std::unordered_map<uint64_t, std::vector<InstanceEntry>> femInstancedBatches;
        std::unordered_map<uint64_t, std::vector<InstanceEntry>> femTransBatches;
        std::unordered_map<uint32_t, uint64_t> nodeFemCacheKeys;
        std::unordered_set<uint64_t> activeFemSigs;
        std::vector<MxGeo::RenderSolidVertex> femSolidTris;
        std::vector<MxGeo::RenderSolidVertex> mbSymbolSolidTris;
        std::vector<MxGeo::RenderSolidVertex> cableSolidTris;
        std::vector<MxGeo::RenderEdgeVertex>  mbSymbolWireLines;
        std::vector<MxGeo::RenderEdgeVertex>  femWireLines;
        std::vector<MxGeo::RenderEdgeVertex>  rbeRibbonLines;
        const float femShrinkFactor = settings.meshShrinkEnabled ? 0.86f : 1.0f;

        auto resolveNodeWorldMatrix = [&](uint32_t nodeId) -> QMatrix4x4 {
            if (selection.postState && selection.postState->postAnimationActive)
            {
                auto it = selection.postState->postNodeWorldMatrices.find(nodeId);
                if (it != selection.postState->postNodeWorldMatrices.end())
                    return it->second;
            }
            return doc.effectiveWorldMatrix(nodeId, settings.explosionFactor);
        };

        auto resolveNodeEffectiveAlpha = [&](const MxGeo::AssemblyNode& node, bool* outPostOverridden = nullptr) -> float {
            float alpha = std::clamp(1.0f - static_cast<float>(node.transparencyPercent) / 100.0f, 0.08f, 1.0f);
            bool overridden = false;
            if (selection.postState && !selection.postState->postNodeOpacityOverrides.empty())
            {
                auto it = selection.postState->postNodeOpacityOverrides.find(node.nodeId);
                if (it != selection.postState->postNodeOpacityOverrides.end())
                {
                    alpha = std::clamp(it->second, 0.08f, 1.0f);
                    overridden = true;
                }
            }
            if (outPostOverridden)
                *outPostOverridden = overridden;
            return alpha;
        };

        for (const MxGeo::AssemblyNode& n : doc.nodes())
        {
            if (n.isSubAssembly || n.protoId == 0 || !doc.isNodeEffectivelyVisible(n.nodeId))
                continue;
            if (selection.postState && selection.postState->hiddenRigidNodeIds.count(n.nodeId))
                continue;

            const QMatrix4x4 worldMtx = resolveNodeWorldMatrix(n.nodeId);
            const QColor effColor     = doc.effectiveNodeColor(n.nodeId);

            // 若该部件实例已关联有限元网格且开启网格显示：
            // 非剖切态按网格数据签名复用 GPU 静态缓冲 + 硬件实例化渲染（单件独立网格互不串扰，全装配享元网格自动合并为单次实例化调用！）；剖切态保留整单元立体锯齿实时剖切
            if (settings.showFiniteElementMesh)
            {
                if (const MxMesh::PartMeshData* pmPtr = selection.resolveMeshForNode(n.nodeId, n.protoId))
                {
                    if (settings.sectionEnabled)
                    {
                        std::vector<MxGeo::RenderEdgeVertex> secRbeWires;
                        MxMesh::MxMeshEngine::buildViewportMeshPrimitives(
                            *pmPtr,
                            worldMtx,
                            effColor,
                            settings.meshQualityColorMode,
                            true,
                            secN,
                            settings.sectionOffset,
                            femSolidTris,
                            secRbeWires,
                            femShrinkFactor);
                        rbeRibbonLines.insert(rbeRibbonLines.end(), secRbeWires.begin(), secRbeWires.end());
                        continue;
                    }

                    const auto& pm = *pmPtr;
                    const auto* protoPtr = doc.prototype(n.protoId);
                    const QColor protoBaseCol = protoPtr ? protoPtr->defaultColor : effColor;
                    uint64_t sig = 14695981039346656037ULL;
                    auto mixHash = [&](uint64_t v) { sig ^= v; sig *= 1099511628211ULL; };
                    mixHash(static_cast<uint64_t>(n.protoId));
                    mixHash(reinterpret_cast<uintptr_t>(pm.nodes.data()));
                    mixHash(pm.nodes.size());
                    mixHash(pm.tris.size());
                    mixHash(pm.quads.size());
                    mixHash(pm.tets.size());
                    mixHash(pm.rbeSpiders.size());
                    mixHash(settings.meshQualityColorMode ? 1ULL : 0ULL);
                    mixHash(settings.meshShrinkEnabled ? 1ULL : 0ULL);
                    mixHash(static_cast<uint64_t>(protoBaseCol.rgba()));
                    if (!pm.nodes.empty())
                    {
                        const float fx = pm.nodes.front().pos.x();
                        uint32_t xBits = 0;
                        std::memcpy(&xBits, &fx, sizeof(uint32_t));
                        mixHash(xBits);
                    }

                    nodeFemCacheKeys[n.nodeId] = sig;
                    activeFemSigs.insert(sig);
                    FemProtoGpuCache& fCache = m_femProtoCache[sig];
                    if (fCache.signatureHash != sig)
                    {
                        if (bgfx::isValid(fCache.solidVb)) { bgfx::destroy(fCache.solidVb); fCache.solidVb = BGFX_INVALID_HANDLE; }
                        if (bgfx::isValid(fCache.solidIb)) { bgfx::destroy(fCache.solidIb); fCache.solidIb = BGFX_INVALID_HANDLE; }
                        if (bgfx::isValid(fCache.wireVb))  { bgfx::destroy(fCache.wireVb);  fCache.wireVb  = BGFX_INVALID_HANDLE; }
                        if (bgfx::isValid(fCache.wireIb))  { bgfx::destroy(fCache.wireIb);  fCache.wireIb  = BGFX_INVALID_HANDLE; }
                        fCache.numSolidIndices   = 0;
                        fCache.numSurfaceIndices = 0;
                        fCache.faceRanges.clear();
                        fCache.numWireIndices    = 0;

                        std::vector<MxGeo::RenderSolidVertex> localTris;
                        std::vector<MxGeo::RenderEdgeVertex>  localWires;
                        std::vector<uint32_t>                 triFaceIds;
                        MxMesh::MxMeshEngine::buildViewportMeshPrimitives(
                            pm, QMatrix4x4(), protoBaseCol, settings.meshQualityColorMode,
                            false, secN, 0.0f, localTris, localWires, femShrinkFactor, &triFaceIds);

                        if (!localTris.empty())
                        {
                            const uint32_t nV    = static_cast<uint32_t>(localTris.size());
                            const uint32_t nTris = nV / 3u;
                            fCache.solidVb = bgfx::createVertexBuffer(
                                bgfx::copy(localTris.data(), nV * sizeof(MxGeo::RenderSolidVertex)), m_solidLayout);

                            // 按 B-Rep geomFaceId 聚合三角面索引区间（1-based 表面在前，geomFaceId==0 主控八面体置尾）
                            // 使已剖分部件的整件选中、运动体高亮与局部面悬停直接复用同一份有限元顶点缓冲，彻底根除 B-Rep/网格弦差 Z-Fighting！
                            uint32_t maxFaceId = protoPtr ? static_cast<uint32_t>(protoPtr->faceMeta.size()) : 0u;
                            for (uint32_t fid : triFaceIds)
                                maxFaceId = std::max(maxFaceId, fid + 1u);
                            fCache.faceRanges.assign(maxFaceId + 1u, SubRange{});

                            std::vector<uint32_t> triOrder(nTris);
                            for (uint32_t ti = 0; ti < nTris; ++ti)
                                triOrder[ti] = ti;
                            if (triFaceIds.size() == nTris)
                            {
                                std::stable_sort(triOrder.begin(), triOrder.end(), [&](uint32_t a, uint32_t b) {
                                    const uint32_t fa = triFaceIds[a];
                                    const uint32_t fb = triFaceIds[b];
                                    if ((fa == 0u) != (fb == 0u))
                                        return fa > 0u; // 真实网格外表面在前，附加靶标置尾
                                    return fa < fb;
                                });
                            }

                            std::vector<uint32_t> idx;
                            idx.reserve(nV);
                            uint32_t surfIdxCount = 0;
                            for (uint32_t ti : triOrder)
                            {
                                const uint32_t fid  = (ti < triFaceIds.size()) ? triFaceIds[ti] : 1u;
                                const uint32_t pos0 = static_cast<uint32_t>(idx.size());
                                idx.push_back(ti * 3u + 0u);
                                idx.push_back(ti * 3u + 1u);
                                idx.push_back(ti * 3u + 2u);
                                if (fid > 0u)
                                {
                                    surfIdxCount += 3u;
                                    if (fid < fCache.faceRanges.size())
                                    {
                                        SubRange& sr = fCache.faceRanges[fid];
                                        if (sr.numIndices == 0)
                                            sr.firstIndex = pos0;
                                        sr.numIndices += 3u;
                                    }
                                }
                            }
                            fCache.solidIb = bgfx::createIndexBuffer(
                                bgfx::copy(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(uint32_t))), BGFX_BUFFER_INDEX32);
                            fCache.numSolidIndices   = static_cast<uint32_t>(idx.size());
                            fCache.numSurfaceIndices = (surfIdxCount > 0u) ? surfIdxCount : fCache.numSolidIndices;
                        }
                        if (!localWires.empty())
                        {
                            const uint32_t nW = static_cast<uint32_t>(localWires.size());
                            fCache.wireVb = bgfx::createVertexBuffer(
                                bgfx::copy(localWires.data(), nW * sizeof(MxGeo::RenderEdgeVertex)), m_edgeLayout);
                            std::vector<uint32_t> idx(nW);
                            for (uint32_t k = 0; k < nW; ++k) idx[k] = k;
                            fCache.wireIb = bgfx::createIndexBuffer(
                                bgfx::copy(idx.data(), nW * sizeof(uint32_t)), BGFX_BUFFER_INDEX32);
                            fCache.numWireIndices = nW;
                        }
                        fCache.signatureHash = sig;
                    }

                    InstanceEntry fEntry;
                    fEntry.nodeId = n.nodeId;
                    fEntry.worldMtx = worldMtx;
                    fEntry.color = settings.meshQualityColorMode
                        ? effColor
                        : MxMesh::MxMeshEngine::normalizeCaeMeshPartColor(effColor);
                    fEntry.hasColorOverride = !settings.meshQualityColorMode && n.colorOverride.has_value();
                    fEntry.alpha = resolveNodeEffectiveAlpha(n);
                    const bool femIsTrans = (fEntry.alpha < 0.995f);
                    if (femIsTrans && bgfx::isValid(targets.oitFb))
                        femTransBatches[sig].push_back(fEntry);
                    else
                        femInstancedBatches[sig].push_back(fEntry);

                    // 将多点耦合 RBE2/RBE3 蜘蛛网与主控十字收集为屏幕空间 SDF 抗锯齿宽带（背景高透明虚化部件自动隐藏或柔化其耦合线，避免干扰当前焦点）
                    if (!pm.rbeSpiders.empty() && fEntry.alpha > 0.30f)
                    {
                        const std::size_t nNodes = pm.nodes.size();
                        const uint8_t spAlpha = static_cast<uint8_t>(std::clamp(std::lround(232.0f * fEntry.alpha), 48L, 232L));
                        const uint8_t msAlpha = static_cast<uint8_t>(std::clamp(std::lround(255.0f * fEntry.alpha), 64L, 255L));
                        for (const auto& rbe : pm.rbeSpiders)
                        {
                            if (rbe.masterNodeId == 0 || rbe.masterNodeId > nNodes)
                                continue;
                            const QVector3D masterW = worldMtx.map(pm.nodes[rbe.masterNodeId - 1].pos);
                            const uint32_t spCol = rbe.isRbe3
                                ? packAbgrColor(152, 70, 245, spAlpha)
                                : packAbgrColor(236, 46, 154, spAlpha);
                            const uint32_t msCol = packAbgrColor(252, 200, 18, msAlpha);
                            const std::size_t totalSlaves = rbe.slaveNodeIds.size();
                            const std::size_t visStride = std::max<std::size_t>(1, totalSlaves / 48);
                            float rSum = 0.0f;
                            int rCnt = 0;
                            for (std::size_t si = 0; si < totalSlaves; si += visStride)
                            {
                                const uint32_t sn = rbe.slaveNodeIds[si];
                                if (sn == 0 || sn > nNodes) continue;
                                const QVector3D slaveW = worldMtx.map(pm.nodes[sn - 1].pos);
                                rSum += (slaveW - masterW).length();
                                ++rCnt;
                                appendLineSeg(rbeRibbonLines, masterW, slaveW, spCol);
                            }
                            const float avgR = (rCnt > 0) ? std::clamp(rSum / float(rCnt) * 0.24f, 1.8f, 6.5f) : 3.2f;
                            append3DCrossMarker(rbeRibbonLines, masterW, avgR, msCol);
                        }
                    }
                    continue;
                }
            }

            InstanceEntry entry;
            entry.nodeId   = n.nodeId;
            entry.worldMtx = worldMtx;
            entry.color    = effColor;
            entry.hasColorOverride = n.colorOverride.has_value();
            bool hasPostAlphaOverride = false;
            entry.alpha    = resolveNodeEffectiveAlpha(n, &hasPostAlphaOverride);
            const bool cadIsTrans = (entry.alpha < 0.995f);

            // 若半透明壳体/护盖处于多体部件表面高亮集中，直接在 OIT 实例色中混入高亮色（后处理分层透视模式下保持精确透明层次）
            if (cadIsTrans && bgfx::isValid(targets.oitFb))
            {
                auto itHl = selection.partSurfaceHighlights.find(n.nodeId);
                if (itHl != selection.partSurfaceHighlights.end())
                {
                    const QColor& hc = itHl->second;
                    entry.color = QColor::fromRgbF(
                        std::clamp(0.15 * effColor.redF()   + 0.85 * hc.redF(),   0.0, 1.0),
                        std::clamp(0.15 * effColor.greenF() + 0.85 * hc.greenF(), 0.0, 1.0),
                        std::clamp(0.15 * effColor.blueF()  + 0.85 * hc.blueF(),  0.0, 1.0));
                    entry.hasColorOverride = true;
                    if (!hasPostAlphaOverride)
                        entry.alpha = std::clamp(std::max(entry.alpha, 0.68f), 0.12f, 0.90f);
                }
                transBatches[n.protoId].push_back(entry);
            }
            else
            {
                opaqueBatches[n.protoId].push_back(entry);
            }
        }

        // 定期回收已被替换或删除的旧有限元网格 GPU 缓冲，防止反复改参剖分累积显存
        if (m_femProtoCache.size() > activeFemSigs.size() + 16)
        {
            for (auto it = m_femProtoCache.begin(); it != m_femProtoCache.end();)
            {
                if (activeFemSigs.count(it->first) == 0)
                {
                    if (bgfx::isValid(it->second.solidVb)) bgfx::destroy(it->second.solidVb);
                    if (bgfx::isValid(it->second.solidIb)) bgfx::destroy(it->second.solidIb);
                    if (bgfx::isValid(it->second.wireVb))  bgfx::destroy(it->second.wireVb);
                    if (bgfx::isValid(it->second.wireIb))  bgfx::destroy(it->second.wireIb);
                    it = m_femProtoCache.erase(it);
                }
                else
                {
                    ++it;
                }
            }
        }

        // 前后处理大一统叠加：柔性体动态变形云图网格 + 三维多体运动副/弹簧阻尼/载荷衬套/驱动/重力符号（草图编辑态自动避让）
        if (selection.postState)
        {
            for (const auto& fb : selection.postState->deformedFlexBatches)
            {
                femSolidTris.insert(femSolidTris.end(), fb.solidTris.begin(), fb.solidTris.end());
                if (selection.postState->showDeformedWireframe)
                    femWireLines.insert(femWireLines.end(), fb.wireLines.begin(), fb.wireLines.end());
            }
            const bool sketchEditingNow = (selection.activeSketch && selection.activeSketch->isActiveInViewport());
            if (!sketchEditingNow)
            {
                MxPostOverlayBuilder::buildMultibodySymbolPrimitives(
                    *selection.postState, mbSymbolSolidTris, mbSymbolWireLines, eyePos, &cableSolidTris);
            }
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
                bgfx::setUniform(m_uEdgeScreenOffset, zeroEdgeOffset);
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

                const float camFlags[4] = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(),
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

            // 0.5 自研商业 CAE 有限元网格实体表面（屏幕空间重心坐标欧氏解析抗锯齿单元边 + 硬件实例化零拷贝绘制）
            const float femPxScale = (baseViewId >= 200) ? 1.85f : 1.0f;
            float femShaderMode = 4.0f;
            if (settings.displayMode == DisplayMode::ShadedOnly ||
                settings.femEdgeMode == FemEdgeDisplayMode::NoMeshEdges)
            {
                femShaderMode = 0.0f;
            }
            else if (settings.displayMode == DisplayMode::HiddenLineDash ||
                     settings.femEdgeMode == FemEdgeDisplayMode::FeatureEdgesOnly)
            {
                femShaderMode = 5.0f;
            }

            for (const auto& kv : femInstancedBatches)
            {
                auto itFg = m_femProtoCache.find(kv.first);
                if (itFg == m_femProtoCache.end() || !bgfx::isValid(itFg->second.solidVb))
                    continue;
                bgfx::InstanceDataBuffer idb{};
                const uint32_t instCount = fillInstanceBuffer(kv.second, idb);
                if (instCount == 0)
                    continue;
                const float camFlags[4] = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), femShaderMode};
                const float noSec[4]    = {0.0f, 0.42f, 0.0f, 0.12f};
                const float femHl[4]    = {0.0f, 0.0f, 0.0f, femPxScale};

                bgfx::setVertexBuffer(0, itFg->second.solidVb);
                bgfx::setIndexBuffer(itFg->second.solidIb);
                bgfx::setInstanceDataBuffer(&idb, 0, instCount);
                bgfx::setUniform(m_uCameraAndFlags, camFlags);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, noSec);
                bgfx::setUniform(m_uHighlightColor, femHl);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                             | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA);
                bgfx::submit(vOpaque, m_progSolidInstanced);
            }
            const auto drawSurfaces = [&](const std::vector<MxGeo::RenderSolidVertex>& vertices,
                                          float mode, float clip)
            {
                if (vertices.empty()) return;
                QMatrix4x4 ident;
                const float white[4]    = {1.0f, 1.0f, 1.0f, 1.0f};
                const float camFlags[4] = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), mode};
                const float secStyle[4] = {clip, 0.42f, 0.0f, 0.12f};
                const float femHl[4]    = {0.0f, 0.0f, 0.0f, femPxScale};

                constexpr uint32_t kTriChunkVerts = 54000; // 3 的整数倍
                for (uint32_t offset = 0; offset < static_cast<uint32_t>(vertices.size()); offset += kTriChunkVerts)
                {
                    const uint32_t cnt = std::min(kTriChunkVerts, static_cast<uint32_t>(vertices.size()) - offset);
                    if (bgfx::getAvailTransientVertexBuffer(cnt, m_solidLayout) < cnt)
                        break;
                    bgfx::TransientVertexBuffer tvb{};
                    bgfx::allocTransientVertexBuffer(&tvb, cnt, m_solidLayout);
                    std::memcpy(tvb.data, vertices.data() + offset, cnt * sizeof(MxGeo::RenderSolidVertex));

                    bgfx::setTransform(ident.constData());
                    bgfx::setVertexBuffer(0, &tvb, 0, cnt);
                    bgfx::setUniform(m_uBaseColor, white);
                    bgfx::setUniform(m_uCameraAndFlags, camFlags);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, secStyle);
                    bgfx::setUniform(m_uHighlightColor, femHl);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                                 | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA);
                    bgfx::submit(vOpaque, m_progSolid);
                }
            };
            // 网格已按单元处理剖面。线缆使用实体受光和当前剖切面。
            drawSurfaces(femSolidTris, femShaderMode, 0.0f);
            drawSurfaces(cableSolidTris, settings.displayMode == DisplayMode::HiddenLineDash ? 1.0f : 0.0f, sectionOn);
            // 0.6 精确子曲面/整件悬停与多选高亮覆盖：
            //     对已显示有限元网格的部件，直接复用其 FemProtoGpuCache 同源顶点缓冲与网格边着色模式（零弦差深度冲突、完整保留单元棱线！）
            auto drawFaceHighlight = [&](const MxGeo::SmartPickHit& hit, const float hlCol[4], float mixRatio) {
                if (!hit.isValid())
                    return;
                if (hit.topoKind != MxGeo::TopoKind::Face && hit.topoKind != MxGeo::TopoKind::Part && hit.topoKind != MxGeo::TopoKind::Solid)
                    return;
                const MxGeo::AssemblyNode* n = doc.node(hit.instanceNodeId);
                if (!n || n->isSubAssembly || !doc.isNodeEffectivelyVisible(n->nodeId))
                    return;
                if (selection.postState && selection.postState->hiddenRigidNodeIds.count(n->nodeId))
                    return;
                if (resolveNodeEffectiveAlpha(*n) < 0.995f && bgfx::isValid(targets.oitFb))
                    return;

                const QMatrix4x4 worldMtx = resolveNodeWorldMatrix(n->nodeId);

                if (settings.showFiniteElementMesh)
                {
                    if (selection.resolveMeshForNode(n->nodeId, n->protoId) != nullptr)
                    {
                        if (settings.sectionEnabled)
                            return; // 剖切锯齿模式下保留清晰四面体断面
                        auto itKey = nodeFemCacheKeys.find(n->nodeId);
                        if (itKey == nodeFemCacheKeys.end())
                            return;
                        auto itFg = m_femProtoCache.find(itKey->second);
                        if (itFg == m_femProtoCache.end() || !bgfx::isValid(itFg->second.solidVb))
                            return;
                        const FemProtoGpuCache& fGpu = itFg->second;
                        uint32_t firstIdx = 0;
                        uint32_t numIdx   = fGpu.numSurfaceIndices > 0 ? fGpu.numSurfaceIndices : fGpu.numSolidIndices;
                        if (hit.topoKind == MxGeo::TopoKind::Face)
                        {
                            if (hit.subShapeIndex == 0 || hit.subShapeIndex >= fGpu.faceRanges.size())
                                return;
                            firstIdx = fGpu.faceRanges[hit.subShapeIndex].firstIndex;
                            numIdx   = fGpu.faceRanges[hit.subShapeIndex].numIndices;
                            if (numIdx == 0)
                                return;
                        }

                        const float effMix = (hit.topoKind == MxGeo::TopoKind::Face) ? mixRatio : (mixRatio * 0.56f);
                        const float baseWhite[4] = {1.0f, 1.0f, 1.0f, 1.0f};
                        const float camFlags[4]  = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), femShaderMode};
                        const float secStyle[4]  = {0.0f, 0.42f, effMix, 0.16f};
                        const float hlScaled[4]  = {hlCol[0], hlCol[1], hlCol[2], femPxScale};

                        bgfx::setTransform(worldMtx.constData());
                        bgfx::setVertexBuffer(0, fGpu.solidVb);
                        bgfx::setIndexBuffer(fGpu.solidIb, firstIdx, numIdx);
                        bgfx::setUniform(m_uBaseColor, baseWhite);
                        bgfx::setUniform(m_uCameraAndFlags, camFlags);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, secStyle);
                        bgfx::setUniform(m_uHighlightColor, hlScaled);
                        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                     | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_MSAA);
                        bgfx::submit(vOpaque, m_progSolid);
                        return;
                    }
                }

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

                const float baseWhite[4] = {1.0f, 1.0f, 1.0f, 1.0f};
                const float camFlags[4]  = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), 0.0f};
                const float secStyle[4]  = {sectionOn, 0.42f, mixRatio, 0.45f};

                bgfx::setTransform(worldMtx.constData());
                bgfx::setVertexBuffer(0, gpu.solidVb);
                bgfx::setIndexBuffer(gpu.solidIb, firstIdx, numIdx);
                bgfx::setUniform(m_uBaseColor, baseWhite);
                bgfx::setUniform(m_uCameraAndFlags, camFlags);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, secStyle);
                bgfx::setUniform(m_uHighlightColor, hlCol);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_MSAA);
                bgfx::submit(vOpaque, m_progSolid);
            };

            // 先绘制面板内非激活拾取控件已选子拓扑面的“临时高亮”（如方向控件 CBRed/CBBlue 或非激活点/面控件钢青蓝），
            // 再绘制当前激活拾取控件的暖橙色“拾取高亮”（同面冲突时激活拾取高亮优先覆盖）
            for (const auto& th : selection.tempTopoHighlights)
            {
                if (!th.hit.isValid() || selection.isSelected(th.hit))
                    continue;
                if (th.hit.topoKind != MxGeo::TopoKind::Face && th.hit.topoKind != MxGeo::TopoKind::Part)
                    continue;
                if (th.hit.topoKind == MxGeo::TopoKind::Part &&
                    selection.partSurfaceHighlights.find(th.hit.instanceNodeId) != selection.partSurfaceHighlights.end())
                {
                    continue;
                }
                const float tempCol[4] = {
                    static_cast<float>(th.color.redF()),
                    static_cast<float>(th.color.greenF()),
                    static_cast<float>(th.color.blueF()),
                    1.0f
                };
                const float tempMix = (th.hit.topoKind == MxGeo::TopoKind::Part) ? 0.24f : 0.56f;
                drawFaceHighlight(th.hit, tempCol, tempMix);
            }

            const float selectedAmber[4] = {1.00f, 0.56f, 0.05f, 1.0f};
            for (const MxGeo::SmartPickHit& sel : selection.selectedHits)
                drawFaceHighlight(sel, selectedAmber, 0.72f);

            // 运动体与多体双构件角色三维表面高亮（保留三维光照与 B-Rep 特征边，alpha<255 时按 alphaF 精确控制激活态/非激活态着色强度）
            for (const auto& kvHl : selection.partSurfaceHighlights)
            {
                MxGeo::SmartPickHit partHit;
                partHit.instanceNodeId = kvHl.first;
                partHit.topoKind       = MxGeo::TopoKind::Part;
                partHit.subShapeIndex  = 1;
                const float cCol[4] = {
                    static_cast<float>(kvHl.second.redF()),
                    static_cast<float>(kvHl.second.greenF()),
                    static_cast<float>(kvHl.second.blueF()),
                    1.0f
                };
                const float surfMix = (kvHl.second.alpha() < 255)
                    ? std::clamp(static_cast<float>(kvHl.second.alphaF()), 0.12f, 0.90f)
                    : 0.80f;
                drawFaceHighlight(partHit, cCol, surfMix);
            }

            if (selection.hoveredHit.isValid() && !selection.isSelected(selection.hoveredHit))
            {
                const float hoverCyan[4] = {0.14f, 0.78f, 0.98f, 1.0f};
                drawFaceHighlight(selection.hoveredHit, hoverCyan, 0.52f);
            }
        }

        // 持久网格与实体共享深度，仅选中轮廓进入上层符号通道。
        std::vector<MxGeo::RenderEdgeVertex> selectedOutlines;
        for (const auto& s : selection.modelSymbols) {
            if (selection.symbolPreviewed(s)) continue;
            const bool selected = selection.symbolSelected(s);
            auto appendEdges = [&](const auto& lines, bool highlight) {
                auto& dst = highlight ? selectedOutlines : femWireLines;
                for (auto v : lines) {
                    const auto pt = s.pose.map(QVector3D(v.px,v.py,v.pz));
                    v.px=pt.x();v.py=pt.y();v.pz=pt.z();
                    if (highlight) v.abgr=0xffca6e13u;
                    dst.push_back(v);
                }
            };
            if (selected && selection.showSelectedSurfaceGrid) appendEdges(s.grid,false);
            appendEdges(s.outline,selected);
            const uint32_t nv=uint32_t(s.vertices.size()),ni=uint32_t(s.indices.size());
            if (!ni || bgfx::getAvailTransientVertexBuffer(nv,m_solidLayout)<nv ||
                bgfx::getAvailTransientIndexBuffer(ni)<ni) continue;
            bgfx::TransientVertexBuffer vb{};
            bgfx::TransientIndexBuffer ib{};
            bgfx::allocTransientVertexBuffer(&vb,nv,m_solidLayout);
            bgfx::allocTransientIndexBuffer(&ib,ni);
            std::memcpy(vb.data,s.vertices.data(),nv*sizeof(MxGeo::RenderSolidVertex));
            std::memcpy(ib.data,s.indices.data(),ni*sizeof(uint16_t));
            const float base[4]={113.f/255,146.f/255,151.f/255,1.f};
            const float active[4]={96.f/255,165.f/255,199.f/255,1.f};
            const float camera[4]={shaderEyePos.x(),shaderEyePos.y(),shaderEyePos.z(),0.f};
            const float section[4]={sectionOn,.42f,0.f,.35f};
            const float none[4]={};
            // CAD 顶面与采样道面可完全共面。仅在面片提交时朝视点微移，
            // 深度偏置小于边线的偏置，既保留轮廓也不改变模型坐标与拾取。
            const float pull = std::min(.75f * safeClipBias / std::max(ndcPerWorldUnit * homScale,1.e-12f),
                                        modelRadius * .00025f);
            QMatrix4x4 surfaceTransform;
            surfaceTransform.translate(-renderCam.forwardDir() * pull);
            surfaceTransform *= s.pose;
            bgfx::setTransform(surfaceTransform.constData());
            bgfx::setVertexBuffer(0,&vb);
            bgfx::setIndexBuffer(&ib);
            bgfx::setUniform(m_uBaseColor,selected?active:base);
            bgfx::setUniform(m_uCameraAndFlags,camera);
            bgfx::setUniform(m_uSectionPlane,sectionPlaneVec);
            bgfx::setUniform(m_uSectionStyle,section);
            bgfx::setUniform(m_uHighlightColor,none);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                         | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA);
            bgfx::submit(vOpaque,m_progSolid);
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
            const float secStyle[4] = {sectionOn, 0.42f, 0.0f, 0.35f};
            const float dxNdc = cadEdgeHalfSpreadPx * ndcPerPxX;
            const float dyNdc = cadEdgeHalfSpreadPx * ndcPerPxY;
            struct EdgeTap { float ox; float oy; float alphaMul; };
            const EdgeTap cadEdgeTaps[5] = {
                {  0.0f,   0.0f,  0.74f },
                { -dxNdc, -dyNdc, 0.36f },
                {  dxNdc, -dyNdc, 0.36f },
                { -dxNdc,  dyNdc, 0.36f },
                {  dxNdc,  dyNdc, 0.36f },
            };

            for (const auto& kv : opaqueBatches)
            {
                auto itGpu = m_protoCache.find(kv.first);
                if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.edgeVb))
                    continue;
                const ProtoGpuCache& gpu = itGpu->second;

                // 可见实线拓扑边（5-Tap 屏幕空间亚像素抗锯齿加粗 ~1.9px + 微深度偏移，缩小视图依然清晰饱满不发虚）
                const float visEdgeParams[4] = {safeClipBias, 0.0f, zoomEdgeAlphaScale, 0.0f};
                for (const EdgeTap& tap : cadEdgeTaps)
                {
                    bgfx::InstanceDataBuffer idb{};
                    const uint32_t instCount = fillInstanceBuffer(kv.second, idb);
                    if (instCount == 0)
                        break;

                    const float edgeCol[4] = {
                        edgeLineRgb[0] / 255.0f,
                        edgeLineRgb[1] / 255.0f,
                        edgeLineRgb[2] / 255.0f,
                        edgeAlpha * tap.alphaMul
                    };
                    const float tapOffset[4] = {tap.ox, tap.oy, 0.0f, 0.0f};
                    bgfx::setVertexBuffer(0, gpu.edgeVb);
                    bgfx::setIndexBuffer(gpu.edgeIb);
                    bgfx::setInstanceDataBuffer(&idb, 0, instCount);
                    bgfx::setUniform(m_uBaseColor, edgeCol);
                    bgfx::setUniform(m_uEdgeParams, visEdgeParams);
                    bgfx::setUniform(m_uEdgeScreenOffset, tapOffset);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, secStyle);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                 | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                    bgfx::submit(vEdges, m_progEdgeInstanced);
                }

                // HLR 消隐虚线模式：对被遮挡背面拓扑边以 DEPTH_TEST_GREATER 绘制虚线！
                if (settings.displayMode == DisplayMode::HiddenLineDash)
                {
                    bgfx::InstanceDataBuffer hidIdb{};
                    const uint32_t hidCount = fillInstanceBuffer(kv.second, hidIdb);
                    if (hidCount > 0)
                    {
                        const float hidCol[4]        = {0.42f, 0.50f, 0.62f, 0.58f};
                        const float hidEdgeParams[4] = {0.0f, 0.24f, 1.0f, 0.0f}; // dashDensity = 0.24 cycles/mm
                        bgfx::setVertexBuffer(0, gpu.edgeVb);
                        bgfx::setIndexBuffer(gpu.edgeIb);
                        bgfx::setInstanceDataBuffer(&hidIdb, 0, hidCount);
                        bgfx::setUniform(m_uBaseColor, hidCol);
                        bgfx::setUniform(m_uEdgeParams, hidEdgeParams);
                        bgfx::setUniform(m_uEdgeScreenOffset, zeroEdgeOffset);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, secStyle);
                        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                     | BGFX_STATE_DEPTH_TEST_GREATER | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                        bgfx::submit(vEdges, m_progEdgeInstanced);
                    }
                }
            }
        }

        // 1.1B 多体符号线框与变形线框（RBE2/RBE3 蜘蛛网统一由下方 SDF 抗锯齿宽带绘制，避免重复 1px 硬线）
        if (!femWireLines.empty())
        {
            QMatrix4x4 ident;
            const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
            const float edgeP[4] = {safeClipBias * 1.25f, 0.0f, 1.0f, 0.0f};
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
                bgfx::setUniform(m_uEdgeScreenOffset, zeroEdgeOffset);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, noSec);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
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
                const float edgeP[4] = {std::max(safeClipBias * 2.5f, 3.5e-5f), 0.0f, 1.0f, 0.0f};
                const float secS[4]  = {sectionOn, 0.42f, 0.0f, 0.35f};
                const float hlDx = 0.68f * edgeDprScale * ndcPerPxX;
                const float hlDy = 0.68f * edgeDprScale * ndcPerPxY;
                const float hlOffs[5][4] = {
                    {  0.0f,  0.0f, 0.0f, 0.0f },
                    { -hlDx, -hlDy, 0.0f, 0.0f },
                    {  hlDx, -hlDy, 0.0f, 0.0f },
                    { -hlDx,  hlDy, 0.0f, 0.0f },
                    {  hlDx,  hlDy, 0.0f, 0.0f },
                };
                for (const auto& hOff : hlOffs)
                {
                    bgfx::setTransform(worldMtx.constData());
                    bgfx::setVertexBuffer(0, gpu.edgeVb);
                    bgfx::setIndexBuffer(gpu.edgeIb, r.firstIndex, r.numIndices);
                    bgfx::setUniform(m_uBaseColor, col);
                    bgfx::setUniform(m_uEdgeParams, edgeP);
                    bgfx::setUniform(m_uEdgeScreenOffset, hOff);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, secS);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                 | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                    bgfx::submit(vEdges, m_progEdge);
                }
            };

            for (const auto& th : selection.tempTopoHighlights)
            {
                if (!th.hit.isValid() || th.hit.topoKind != MxGeo::TopoKind::Edge || selection.isSelected(th.hit))
                    continue;
                const float tCol[4] = {
                    static_cast<float>(th.color.redF()),
                    static_cast<float>(th.color.greenF()),
                    static_cast<float>(th.color.blueF()),
                    0.95f
                };
                drawEdgeHighlight(th.hit, tCol);
            }

            // 多体角色三维表面高亮部件（alpha < 255）：同步绘制角色色 B-Rep 特征边（激活焦点态高光提亮，非激活态柔和轮廓提亮），令深灰小螺栓与嵌套零件同样一目了然
            for (const auto& kvHl : selection.partSurfaceHighlights)
            {
                if (kvHl.second.alpha() >= 255)
                    continue;
                const MxGeo::AssemblyNode* n = doc.node(kvHl.first);
                if (!n || n->isSubAssembly || !doc.isNodeEffectivelyVisible(n->nodeId))
                    continue;
                if (selection.postState && selection.postState->hiddenRigidNodeIds.count(n->nodeId))
                    continue;
                auto itGpu = m_protoCache.find(n->protoId);
                if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.edgeVb) || itGpu->second.numEdgeIndices == 0)
                    continue;
                const ProtoGpuCache& gpu = itGpu->second;
                const bool isFocusedRole = (kvHl.second.alpha() >= 200);
                const float lift = isFocusedRole ? 0.34f : 0.10f;
                const float pEdgeCol[4] = {
                    std::min(1.0f, static_cast<float>(kvHl.second.redF())   * (1.0f - lift) + lift),
                    std::min(1.0f, static_cast<float>(kvHl.second.greenF()) * (1.0f - lift) + lift),
                    std::min(1.0f, static_cast<float>(kvHl.second.blueF())  * (1.0f - lift) + lift),
                    isFocusedRole ? 0.98f : 0.88f
                };
                const QMatrix4x4 worldMtx = resolveNodeWorldMatrix(n->nodeId);
                const float edgeP[4] = {std::max(safeClipBias * 2.5f, 3.5e-5f), 0.0f, 1.0f, 0.0f};
                const float secS[4]  = {sectionOn, 0.42f, 0.0f, 0.35f};
                const float rlDx = 0.56f * edgeDprScale * ndcPerPxX;
                const float rlDy = 0.56f * edgeDprScale * ndcPerPxY;
                const float rlOffs[5][4] = {
                    {  0.0f,  0.0f, 0.0f, 0.0f },
                    { -rlDx, -rlDy, 0.0f, 0.0f },
                    {  rlDx, -rlDy, 0.0f, 0.0f },
                    { -rlDx,  rlDy, 0.0f, 0.0f },
                    {  rlDx,  rlDy, 0.0f, 0.0f },
                };
                for (const auto& rOff : rlOffs)
                {
                    bgfx::setTransform(worldMtx.constData());
                    bgfx::setVertexBuffer(0, gpu.edgeVb);
                    bgfx::setIndexBuffer(gpu.edgeIb, 0, gpu.numEdgeIndices);
                    bgfx::setUniform(m_uBaseColor, pEdgeCol);
                    bgfx::setUniform(m_uEdgeParams, edgeP);
                    bgfx::setUniform(m_uEdgeScreenOffset, rOff);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, secS);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                 | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                    bgfx::submit(vEdges, m_progEdge);
                }
            }

            const float selCol[4] = {1.0f, 0.56f, 0.0f, 1.0f};
            const float hovCol[4] = {0.0f, 0.88f, 1.0f, 1.0f};
            for (const auto& sel : selection.selectedHits)
                drawEdgeHighlight(sel, selCol);
            if (selection.hoveredHit.isValid())
                drawEdgeHighlight(selection.hoveredHit, hovCol);

            // 动态构建智能推理轴心线、端面圆心捕捉十字与顶点标记（无深度遮挡，清晰透视孔心！）
            std::vector<MxGeo::RenderEdgeVertex> overlayLines;
            auto appendInferenceGizmoColored = [&](const MxGeo::SmartPickHit& hit, uint32_t mainCol, uint32_t snapCol) {
                if (!hit.isValid())
                    return;
                if (hit.topoKind == MxGeo::TopoKind::Vertex)
                {
                    append3DCrossMarker(overlayLines, hit.worldHitPoint, 3.2f, mainCol);
                }
                if (hit.hasAnalyticInference && hit.worldFeature.hasInferredAxis())
                {
                    const QVector3D ext = hit.worldFeature.axis * 6.0f;
                    appendLineSeg(overlayLines, hit.worldFeature.axisEndA - ext, hit.worldFeature.axisEndB + ext, mainCol);
                    append3DCrossMarker(overlayLines, hit.snappedWorldCenter, 3.4f, snapCol);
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

            for (const auto& th : selection.tempTopoHighlights)
            {
                if (!th.hit.isValid() || selection.isSelected(th.hit))
                    continue;
                const uint32_t tCol = packAbgrColor(
                    static_cast<uint8_t>(th.color.red()),
                    static_cast<uint8_t>(th.color.green()),
                    static_cast<uint8_t>(th.color.blue()),
                    245);
                appendInferenceGizmoColored(th.hit, tCol, tCol);
            }

            const uint32_t selInfCol  = packAbgrColor(255, 168, 0, 255);
            const uint32_t hovInfCol  = packAbgrColor(0, 230, 255, 255);
            const uint32_t snapPinCol = packAbgrColor(255, 64, 129, 255);
            for (const auto& sel : selection.selectedHits)
                appendInferenceGizmoColored(sel, selInfCol, snapPinCol);
            if (selection.hoveredHit.isValid())
                appendInferenceGizmoColored(selection.hoveredHit, hovInfCol, snapPinCol);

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
                bgfx::setUniform(m_uEdgeScreenOffset, zeroEdgeOffset);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, noSec);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA);
                bgfx::submit(vEdges, m_progEdge);
            }
        }

        // 通用解析 SDF 亚像素抗锯齿宽带线段扩展器（供完成态三维草图与编辑态活动草图/操纵器统一调用）
        const float ssaaScaleForRibbon = (baseViewId >= 200) ? 2.0f : 1.0f;
        const float screenPxWorldForRibbon = std::max(worldPerPx * ssaaScaleForRibbon, 1.0e-5f);
        const float aaPadPxForRibbon = (ssaaScaleForRibbon > 1.5f) ? 0.74f : 1.02f;
        auto appendSdfRibbonQuads = [&](const std::vector<MxGeo::RenderEdgeVertex>& srcLines,
                                        std::vector<MxGeo::RenderSolidVertex>& dstTris,
                                        float depthPullWorld,
                                        float widthScale = 1.0f) {
            const uint32_t nSrc = static_cast<uint32_t>(srcLines.size());
            if (nSrc < 2)
                return;
            const QVector3D camFwdR   = renderCam.forwardDir();
            const QVector3D camRightR = renderCam.rightDir();
            const QVector3D camUpR    = renderCam.upDir();
            const QVector3D ribbonTagNrm(1.0f, 0.0f, 0.0f); // z <= 0.5 标识 SDF 曲线宽带

            dstTris.reserve(dstTris.size() + static_cast<std::size_t>(nSrc) * 3);
            for (uint32_t li = 0; li + 1 < nSrc; li += 2)
            {
                const auto& v0 = srcLines[li];
                const auto& v1 = srcLines[li + 1];
                const QVector3D rawA(v0.px, v0.py, v0.pz);
                const QVector3D rawB(v1.px, v1.py, v1.pz);
                const QVector3D seg = rawB - rawA;
                const float segLen = seg.length();
                if (segLen < 1.0e-5f)
                    continue;
                const QVector3D dir = seg / segLen;
                const QVector3D viewRay = renderCam.isOrthographic()
                    ? camFwdR
                    : (rawA - eyePos).normalized();
                QVector3D side = QVector3D::crossProduct(dir, viewRay);
                if (side.lengthSquared() < 1.0e-8f)
                    side = QVector3D::crossProduct(dir, camUpR);
                if (side.lengthSquared() < 1.0e-8f)
                    side = camRightR;
                side.normalize();

                const uint32_t aByte = (v0.abgr >> 24) & 0xFFu;
                const float coreHalfPx = ((aByte < 140u) ? 0.52f
                                        : (aByte < 200u) ? 0.80f
                                        : (aByte < 238u) ? 1.05f
                                                         : 1.32f) * widthScale;
                const float totalHalfPx = coreHalfPx + aaPadPxForRibbon;
                const float coreRatio   = coreHalfPx / totalHalfPx;
                const float halfW       = totalHalfPx * screenPxWorldForRibbon;
                const float capFactor   = (aByte >= 220u) ? 0.62f : 0.25f;
                const QVector3D cap     = dir * (coreHalfPx * capFactor * screenPxWorldForRibbon);
                const QVector3D pullVec = viewRay * depthPullWorld;
                const QVector3D a0      = rawA - pullVec - cap;
                const QVector3D b0      = rawB - pullVec + cap;
                const QVector3D wVec    = side * halfW;

                const MxGeo::RenderSolidVertex q0{a0.x() - wVec.x(), a0.y() - wVec.y(), a0.z() - wVec.z(),
                                                  ribbonTagNrm.x(), ribbonTagNrm.y(), ribbonTagNrm.z(), v0.abgr, coreRatio, -1.0f};
                const MxGeo::RenderSolidVertex q1{b0.x() - wVec.x(), b0.y() - wVec.y(), b0.z() - wVec.z(),
                                                  ribbonTagNrm.x(), ribbonTagNrm.y(), ribbonTagNrm.z(), v1.abgr, coreRatio, -1.0f};
                const MxGeo::RenderSolidVertex q2{b0.x() + wVec.x(), b0.y() + wVec.y(), b0.z() + wVec.z(),
                                                  ribbonTagNrm.x(), ribbonTagNrm.y(), ribbonTagNrm.z(), v1.abgr, coreRatio,  1.0f};
                const MxGeo::RenderSolidVertex q3{a0.x() + wVec.x(), a0.y() + wVec.y(), a0.z() + wVec.z(),
                                                  ribbonTagNrm.x(), ribbonTagNrm.y(), ribbonTagNrm.z(), v0.abgr, coreRatio,  1.0f};

                dstTris.push_back(q0); dstTris.push_back(q1); dstTris.push_back(q2);
                dstTris.push_back(q0); dstTris.push_back(q2); dstTris.push_back(q3);
            }
        };

        // 在 OIT 半透明合成之前绘制 RBE2/RBE3 多点耦合 SDF 宽带（严格遵守前景不透明实体深度遮挡，绝不穿透前景不透明轴/运动副，并由前景半透明壳体自然蒙纱）
        if (!rbeRibbonLines.empty())
        {
            std::vector<MxGeo::RenderSolidVertex> rbeRibbonTris;
            appendSdfRibbonQuads(rbeRibbonLines, rbeRibbonTris, screenPxWorldForRibbon * 0.45f, 1.02f);

            QMatrix4x4 ident;
            const float white[4]       = {1.0f, 1.0f, 1.0f, 1.0f};
            const float sdfFlags[4]    = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), 3.0f};
            const float secStyleRbe[4] = {sectionOn, 0.40f, 0.0f, 0.28f};
            const float zeroHl[4]      = {0.0f, 0.0f, 0.0f, 0.0f};
            constexpr uint32_t kRbeChunk = 54000;

            for (uint32_t off = 0; off < static_cast<uint32_t>(rbeRibbonTris.size()); off += kRbeChunk)
            {
                const uint32_t cnt = std::min(kRbeChunk, static_cast<uint32_t>(rbeRibbonTris.size()) - off);
                if (bgfx::getAvailTransientVertexBuffer(cnt, m_solidLayout) < cnt)
                    break;
                bgfx::TransientVertexBuffer tvb{};
                bgfx::allocTransientVertexBuffer(&tvb, cnt, m_solidLayout);
                std::memcpy(tvb.data, rbeRibbonTris.data() + off, cnt * sizeof(MxGeo::RenderSolidVertex));

                bgfx::setTransform(ident.constData());
                bgfx::setVertexBuffer(0, &tvb, 0, cnt);
                bgfx::setUniform(m_uBaseColor, white);
                bgfx::setUniform(m_uCameraAndFlags, sdfFlags);
                bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                bgfx::setUniform(m_uSectionStyle, secStyleRbe);
                bgfx::setUniform(m_uHighlightColor, zeroHl);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                bgfx::submit(vEdges, m_progSolid);
            }
        }

        // 收集所有已完成且处于显示态的 2D/3D 草图纯净三维曲线（退出草图后在三维视口中持久清晰可见！）
        std::vector<MxGeo::RenderEdgeVertex> finishedSketchLines;
        bool hasHighlightedFinishedSketch = false;
        if (selection.allSketches)
        {
            for (int si = 0; si < static_cast<int>(selection.allSketches->size()); ++si)
            {
                const auto* sk = (*selection.allSketches)[static_cast<std::size_t>(si)].get();
                if (!sk || sk->isActiveInViewport() || !sk->isVisible())
                    continue;
                const bool isSel = (si == selection.selectedFinishedSketchIndex);
                const bool isHov = (si == selection.hoveredFinishedSketchIndex);
                if (isSel || isHov)
                    hasHighlightedFinishedSketch = true;
                sk->buildFinished3DOverlayLines(finishedSketchLines, isSel, isHov, screenPxWorldForRibbon);
            }
        }

        // ================= View 2 & 3: Weighted Blended OIT 顺序无关半透明累积与合成 + 完成态三维草图 =================
        const bool hasOitTrans = (!transBatches.empty() || !femTransBatches.empty()) && bgfx::isValid(targets.oitFb) && drawSolidFaces;
        if (hasOitTrans)
        {
            bgfx::setViewFrameBuffer(vOitAccum, targets.oitFb);
            bgfx::setViewRect(vOitAccum, 0, 0, vpW, vpH);
            // MRT0 清为色板 0 (0,0,0,0)，MRT1 清为色板 1 (1,1,1,1)，保留共享深度缓冲不清除！
            bgfx::setViewClear(vOitAccum, BGFX_CLEAR_COLOR, 1.0f, 0, 0, 1);
            bgfx::setViewTransform(vOitAccum, viewMtx.constData(), projMtx.constData());
            bgfx::touch(vOitAccum);

            const uint64_t oitBaseState = BGFX_STATE_WRITE_RGB
                                        | BGFX_STATE_WRITE_A
                                        | BGFX_STATE_DEPTH_TEST_LESS
                                        | BGFX_STATE_BLEND_INDEPENDENT
                                        | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_ONE);
            const uint32_t oitRt1Blend = BGFX_STATE_BLEND_FUNC_RT_1(BGFX_STATE_BLEND_ZERO, BGFX_STATE_BLEND_INV_SRC_COLOR);

            const float camFlags[4] = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), 0.0f};
            const float secStyle[4] = {sectionOn, 0.42f, 0.0f, 0.36f};
            const float zeroHl[4]   = {0.0f, 0.0f, 0.0f, 0.0f};
            // OIT 半透明不写深度缓冲，仅对不透明实体/网格深度做遮挡测试：
            // 背面与正面均采用正向微推远偏置 (+1.6e-4 / +5.5e-5)，彻底杜绝共面贴合半透明几何面穿透到不透明网格表面之上！
            const float oitBackParams[4]  = {1.6e-4f * homScale, 0.42f, 1.0f, 0.0f};
            const float oitFrontParams[4] = {5.5e-5f * homScale, 1.00f, 0.0f, 0.0f};

            for (const auto& kv : transBatches)
            {
                auto itGpu = m_protoCache.find(kv.first);
                if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.solidVb))
                    continue;
                const ProtoGpuCache& gpu = itGpu->second;

                // 2A. 提交半透明体内壁背面
                {
                    bgfx::InstanceDataBuffer idbBack{};
                    const uint32_t instCount = fillInstanceBuffer(kv.second, idbBack);
                    if (instCount > 0)
                    {
                        bgfx::setVertexBuffer(0, gpu.solidVb);
                        bgfx::setIndexBuffer(gpu.solidIb);
                        bgfx::setInstanceDataBuffer(&idbBack, 0, instCount);
                        bgfx::setUniform(m_uCameraAndFlags, camFlags);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, secStyle);
                        bgfx::setUniform(m_uHighlightColor, zeroHl);
                        bgfx::setUniform(m_uOitParams, oitBackParams);
                        bgfx::setState(oitBaseState | BGFX_STATE_CULL_CCW, oitRt1Blend);
                        bgfx::submit(vOitAccum, m_progOitAccumInst);
                    }
                }

                // 2B. 提交半透明体外表面正面
                {
                    bgfx::InstanceDataBuffer idbFront{};
                    const uint32_t instCount = fillInstanceBuffer(kv.second, idbFront);
                    if (instCount > 0)
                    {
                        bgfx::setVertexBuffer(0, gpu.solidVb);
                        bgfx::setIndexBuffer(gpu.solidIb);
                        bgfx::setInstanceDataBuffer(&idbFront, 0, instCount);
                        bgfx::setUniform(m_uCameraAndFlags, camFlags);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, secStyle);
                        bgfx::setUniform(m_uHighlightColor, zeroHl);
                        bgfx::setUniform(m_uOitParams, oitFrontParams);
                        bgfx::setState(oitBaseState | BGFX_STATE_CULL_CW, oitRt1Blend);
                        bgfx::submit(vOitAccum, m_progOitAccumInst);
                    }
                }
            }

            // 2C. 半透明有限元网格部件（带半透明重心坐标单元棱线，保持已剖分半透明件与透视聚焦模式通透一致）
            if (!femTransBatches.empty())
            {
                const float femPxScaleOit = (baseViewId >= 200) ? 1.85f : 1.0f;
                float femModeOit = 4.0f;
                if (settings.displayMode == DisplayMode::ShadedOnly ||
                    settings.femEdgeMode == FemEdgeDisplayMode::NoMeshEdges)
                    femModeOit = 0.0f;
                else if (settings.displayMode == DisplayMode::HiddenLineDash ||
                         settings.femEdgeMode == FemEdgeDisplayMode::FeatureEdgesOnly)
                    femModeOit = 5.0f;

                const float camFlagsFem[4] = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), femModeOit};
                const float secStyleFem[4] = {0.0f, 0.42f, 0.0f, 0.14f};
                const float hlScaleFem[4]  = {0.0f, 0.0f, 0.0f, femPxScaleOit};

                for (const auto& kv : femTransBatches)
                {
                    auto itFg = m_femProtoCache.find(kv.first);
                    if (itFg == m_femProtoCache.end() || !bgfx::isValid(itFg->second.solidVb))
                        continue;
                    const FemProtoGpuCache& fGpu = itFg->second;
                    const uint32_t nSurf = fGpu.numSurfaceIndices > 0 ? fGpu.numSurfaceIndices : fGpu.numSolidIndices;

                    {
                        bgfx::InstanceDataBuffer idbBack{};
                        const uint32_t instCount = fillInstanceBuffer(kv.second, idbBack);
                        if (instCount > 0)
                        {
                            bgfx::setVertexBuffer(0, fGpu.solidVb);
                            bgfx::setIndexBuffer(fGpu.solidIb, 0, nSurf);
                            bgfx::setInstanceDataBuffer(&idbBack, 0, instCount);
                            bgfx::setUniform(m_uCameraAndFlags, camFlagsFem);
                            bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                            bgfx::setUniform(m_uSectionStyle, secStyleFem);
                            bgfx::setUniform(m_uHighlightColor, hlScaleFem);
                            bgfx::setUniform(m_uOitParams, oitBackParams);
                            bgfx::setState(oitBaseState | BGFX_STATE_CULL_CCW, oitRt1Blend);
                            bgfx::submit(vOitAccum, m_progOitAccumInst);
                        }
                    }
                    {
                        bgfx::InstanceDataBuffer idbFront{};
                        const uint32_t instCount = fillInstanceBuffer(kv.second, idbFront);
                        if (instCount > 0)
                        {
                            bgfx::setVertexBuffer(0, fGpu.solidVb);
                            bgfx::setIndexBuffer(fGpu.solidIb, 0, nSurf);
                            bgfx::setInstanceDataBuffer(&idbFront, 0, instCount);
                            bgfx::setUniform(m_uCameraAndFlags, camFlagsFem);
                            bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                            bgfx::setUniform(m_uSectionStyle, secStyleFem);
                            bgfx::setUniform(m_uHighlightColor, hlScaleFem);
                            bgfx::setUniform(m_uOitParams, oitFrontParams);
                            bgfx::setState(oitBaseState | BGFX_STATE_CULL_CW, oitRt1Blend);
                            bgfx::submit(vOitAccum, m_progOitAccumInst);
                        }
                    }
                }
            }
        }

        if (hasOitTrans || !finishedSketchLines.empty())
        {
            // View 3: 将 OIT 累积缓冲全屏混合回主目标帧缓冲，并在主深度清除前利用真实三维深度绘制完成态三维草图
            bgfx::setViewFrameBuffer(vOitComp, targets.targetFb);
            bgfx::setViewRect(vOitComp, 0, 0, vpW, vpH);
            bgfx::setViewClear(vOitComp, BGFX_CLEAR_NONE);
            bgfx::setViewTransform(vOitComp, viewMtx.constData(), projMtx.constData());
            bgfx::touch(vOitComp);

            if (hasOitTrans)
            {
                submitFullscreenQuad(m_screenQuadLayout);
                bgfx::setTexture(0, m_sOitAccum,  targets.oitAccumTex);
                bgfx::setTexture(1, m_sOitReveal, targets.oitRevealTex);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA));
                bgfx::submit(vOitComp, m_progOitBlit);

                if (drawFeatureEdges && !transBatches.empty())
                {
                    const float transDx = 0.36f * edgeDprScale * edgeZoomSpreadKeep * ndcPerPxX;
                    const float transDy = 0.36f * edgeDprScale * edgeZoomSpreadKeep * ndcPerPxY;
                    const float transOffs[3][4] = {
                        {    0.0f,    0.0f, 0.0f, 0.0f },
                        { -transDx, -transDy, 0.0f, 0.0f },
                        {  transDx,  transDy, 0.0f, 0.0f },
                    };
                    const float transEdgeCol[4] = {0.18f, 0.32f, 0.52f, 0.34f};
                    // 对半透明壳体特征线使用微负偏置（即深度微推远 +4.5e-5），防止共面贴合透明件边线刺破不透明网格表面
                    const float visEdgeParams[4] = {-4.5e-5f * homScale, 0.0f, zoomEdgeAlphaScale, 0.0f};
                    const float secStyle[4] = {sectionOn, 0.42f, 0.0f, 0.35f};

                    for (const auto& kv : transBatches)
                    {
                        auto itGpu = m_protoCache.find(kv.first);
                        if (itGpu == m_protoCache.end() || !bgfx::isValid(itGpu->second.edgeVb))
                            continue;
                        const ProtoGpuCache& gpu = itGpu->second;

                        for (const auto& tOff : transOffs)
                        {
                            bgfx::InstanceDataBuffer idb{};
                            const uint32_t instCount = fillInstanceBuffer(kv.second, idb);
                            if (instCount == 0)
                                break;

                            bgfx::setVertexBuffer(0, gpu.edgeVb);
                            bgfx::setIndexBuffer(gpu.edgeIb);
                            bgfx::setInstanceDataBuffer(&idb, 0, instCount);
                            bgfx::setUniform(m_uBaseColor, transEdgeCol);
                            bgfx::setUniform(m_uEdgeParams, visEdgeParams);
                            bgfx::setUniform(m_uEdgeScreenOffset, tOff);
                            bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                            bgfx::setUniform(m_uSectionStyle, secStyle);
                            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                         | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA);
                            bgfx::submit(vOitComp, m_progEdgeInstanced);
                        }
                    }
                }

                // 在 OIT 合成后补绘位于半透明壳体零件上的子拓扑面临时高亮与拾取高亮，避免被 OIT 全屏合成覆盖冲淡
                auto drawTransNodeFaceHighlight = [&](const MxGeo::SmartPickHit& hit, const float hlCol[4], float alphaVal) {
                    if (!hit.isValid() || (hit.topoKind != MxGeo::TopoKind::Face && hit.topoKind != MxGeo::TopoKind::Part))
                        return;
                    const MxGeo::AssemblyNode* n = doc.node(hit.instanceNodeId);
                    if (!n || n->isSubAssembly || resolveNodeEffectiveAlpha(*n) >= 0.995f || !doc.isNodeEffectivelyVisible(n->nodeId))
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
                    const float baseWhite[4]  = {1.0f, 1.0f, 1.0f, alphaVal};
                    const float camFlagsT[4]  = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), 0.0f};
                    const float secStyleT[4]  = {sectionOn, 0.42f, 0.78f, 0.45f};
                    bgfx::setTransform(worldMtx.constData());
                    bgfx::setVertexBuffer(0, gpu.solidVb);
                    bgfx::setIndexBuffer(gpu.solidIb, firstIdx, numIdx);
                    bgfx::setUniform(m_uBaseColor, baseWhite);
                    bgfx::setUniform(m_uCameraAndFlags, camFlagsT);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, secStyleT);
                    bgfx::setUniform(m_uHighlightColor, hlCol);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                 | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                    bgfx::submit(vOitComp, m_progSolid);
                };

                for (const auto& th : selection.tempTopoHighlights)
                {
                    if (!th.hit.isValid() || selection.isSelected(th.hit))
                        continue;
                    if (th.hit.topoKind == MxGeo::TopoKind::Part &&
                        selection.partSurfaceHighlights.find(th.hit.instanceNodeId) != selection.partSurfaceHighlights.end())
                    {
                        continue;
                    }
                    const float tCol[4] = {
                        static_cast<float>(th.color.redF()),
                        static_cast<float>(th.color.greenF()),
                        static_cast<float>(th.color.blueF()),
                        1.0f
                    };
                    drawTransNodeFaceHighlight(th.hit, tCol, 0.44f);
                }
                for (const auto& kvHl : selection.partSurfaceHighlights)
                {
                    MxGeo::SmartPickHit partHit;
                    partHit.instanceNodeId = kvHl.first;
                    partHit.topoKind       = MxGeo::TopoKind::Part;
                    partHit.subShapeIndex  = 1;
                    const float cCol[4] = {
                        static_cast<float>(kvHl.second.redF()),
                        static_cast<float>(kvHl.second.greenF()),
                        static_cast<float>(kvHl.second.blueF()),
                        1.0f
                    };
                    const float surfMix = (kvHl.second.alpha() < 255)
                        ? std::clamp(static_cast<float>(kvHl.second.alphaF()) * 0.65f, 0.12f, 0.62f)
                        : 0.48f;
                    drawTransNodeFaceHighlight(partHit, cCol, surfMix);
                }
                const float selAmberT[4] = {1.00f, 0.56f, 0.05f, 1.0f};
                for (const auto& sel : selection.selectedHits)
                    drawTransNodeFaceHighlight(sel, selAmberT, (sel.topoKind == MxGeo::TopoKind::Part) ? 0.30f : 0.52f);
            }

            if (!finishedSketchLines.empty())
            {
                std::vector<MxGeo::RenderSolidVertex> finRibbonTris;
                // 微量拉近 0.55px 世界距离，保证直接附着于实体平面上的完成态草图无任何共面遮挡或闪烁
                appendSdfRibbonQuads(finishedSketchLines,
                                     finRibbonTris,
                                     screenPxWorldForRibbon * 0.55f,
                                     hasHighlightedFinishedSketch ? 1.12f : 0.96f);

                QMatrix4x4 ident;
                const float white[4]   = {1.0f, 1.0f, 1.0f, 1.0f};
                const float xrayCol[4] = {1.0f, 1.0f, 1.0f, hasHighlightedFinishedSketch ? 0.56f : 0.30f};
                const float sdfFlags[4] = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), 3.0f};
                const float noSec[4]   = {0.0f, 0.40f, 0.0f, 0.28f};
                const float zeroHl[4]  = {0.0f, 0.0f, 0.0f, 0.0f};
                constexpr uint32_t kFinChunk = 54000;

                for (uint32_t off = 0; off < static_cast<uint32_t>(finRibbonTris.size()); off += kFinChunk)
                {
                    const uint32_t cnt = std::min(kFinChunk, static_cast<uint32_t>(finRibbonTris.size()) - off);
                    if (bgfx::getAvailTransientVertexBuffer(cnt, m_solidLayout) < cnt)
                        break;
                    bgfx::TransientVertexBuffer tvb{};
                    bgfx::allocTransientVertexBuffer(&tvb, cnt, m_solidLayout);
                    std::memcpy(tvb.data, finRibbonTris.data() + off, cnt * sizeof(MxGeo::RenderSolidVertex));

                    // 1) 未遮挡部分（空场景、实体前方或附着表面上）：100% 锐利抗锯齿实线呈现
                    bgfx::setTransform(ident.constData());
                    bgfx::setVertexBuffer(0, &tvb, 0, cnt);
                    bgfx::setUniform(m_uBaseColor, white);
                    bgfx::setUniform(m_uCameraAndFlags, sdfFlags);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, noSec);
                    bgfx::setUniform(m_uHighlightColor, zeroHl);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                 | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                    bgfx::submit(vOitComp, m_progSolid);

                    // 2) 被不透明零件遮挡部分（如位于壳体内部基准面上的草图）：柔和透视显影，确保任何视角下均可见可拾取
                    bgfx::setTransform(ident.constData());
                    bgfx::setVertexBuffer(0, &tvb, 0, cnt);
                    bgfx::setUniform(m_uBaseColor, xrayCol);
                    bgfx::setUniform(m_uCameraAndFlags, sdfFlags);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, noSec);
                    bgfx::setUniform(m_uHighlightColor, zeroHl);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                 | BGFX_STATE_DEPTH_TEST_GREATER | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                    bgfx::submit(vOitComp, m_progSolid);
                }
            }
        }

        // ================= View 4: 2D/3D 草图封闭域着色与尺寸约束标注 + 空间测距标尺 + 3D Transform Gizmo =================
        {
            std::vector<MxGeo::RenderSolidVertex> gizmoTris;
            std::vector<MxGeo::RenderEdgeVertex> gizmoLines=std::move(selectedOutlines);
            std::vector<MxGeo::RenderSolidVertex> sketchShadedTris;

            const float ssaaScaleForSk = (baseViewId >= 200) ? 2.0f : 1.0f;
            const float skWorldPerPx = std::max(worldPerPx * ssaaScaleForSk, 1.0e-4f);

            if (selection.activeSketch && selection.activeSketch->isActiveInViewport())
            {
                const auto* sk = selection.activeSketch;
                const auto& pv = selection.sketchPreview;
                sk->buildShadedProfileTriangles(sketchShadedTris);
                sk->buildViewportOverlayLines(gizmoLines, true, &pv.selectedSketchEntities, skWorldPerPx);

                // 实时绘制交互式草图橡皮筋动态预览与捕捉靶标（青色预览线 + 耀金磁吸十字）
                if (pv.activeTool != SketchDrawTool::SelectAndDrag && pv.hasHover)
                {
                    const uint32_t previewCol = pv.drawAsConstruction
                        ? packAbgrColor(245, 158, 11, 240)
                        : packAbgrColor(0, 224, 255, 245);
                    const uint32_t guideCol   = packAbgrColor(148, 163, 184, 185);
                    const uint32_t snapCol    = pv.snappedToPoint
                        ? packAbgrColor(250, 204, 21, 255)
                        : packAbgrColor(56, 189, 248, 235);
                    const float crossHalf = std::clamp(skWorldPerPx * 6.5f, 1.2f, 18.0f);

                    if (!sk->is3DSketch())
                    {
                        const auto& pl = sk->sketchPlane();
                        const QVector3D hovW = pl.toWorld(pv.hoverUv);
                        appendLineSeg(gizmoLines, hovW - pl.xAxis * crossHalf, hovW + pl.xAxis * crossHalf, snapCol);
                        appendLineSeg(gizmoLines, hovW - pl.yAxis * crossHalf, hovW + pl.yAxis * crossHalf, snapCol);
                        if (pv.snappedToPoint)
                            append3DCircleRing(gizmoLines, hovW, pl.normal, crossHalf * 0.72f, snapCol);

                        if (pv.stepIndex == 0 && pv.hasLockedPrimary && pv.lockedPrimaryMm > 0.1)
                        {
                            if (pv.activeTool == SketchDrawTool::DrawCircle)
                            {
                                const float r = static_cast<float>(pv.circleInputAsDiameter ? (0.5 * pv.lockedPrimaryMm) : pv.lockedPrimaryMm);
                                append3DCircleRing(gizmoLines, hovW, pl.normal, r, previewCol);
                            }
                            else if ((pv.activeTool == SketchDrawTool::DrawRectangle || pv.activeTool == SketchDrawTool::DrawCenterRect)
                                     && pv.hasLockedSecondary && pv.lockedSecondaryMm > 0.1)
                            {
                                const float w = static_cast<float>(pv.lockedPrimaryMm);
                                const float h = static_cast<float>(pv.lockedSecondaryMm);
                                const QVector2D base = (pv.activeTool == SketchDrawTool::DrawCenterRect)
                                    ? (pv.hoverUv - QVector2D(0.5f * w, 0.5f * h))
                                    : pv.hoverUv;
                                const QVector3D c0 = pl.toWorld(base);
                                const QVector3D c1 = pl.toWorld(base + QVector2D(w, 0.0f));
                                const QVector3D c2 = pl.toWorld(base + QVector2D(w, h));
                                const QVector3D c3 = pl.toWorld(base + QVector2D(0.0f, h));
                                appendLineSeg(gizmoLines, c0, c1, previewCol);
                                appendLineSeg(gizmoLines, c1, c2, previewCol);
                                appendLineSeg(gizmoLines, c2, c3, previewCol);
                                appendLineSeg(gizmoLines, c3, c0, previewCol);
                            }
                        }

                        if (pv.activeTool == SketchDrawTool::RapidDimension && pv.pendingEntityA != 0)
                        {
                            if (const auto* eA = sk->solver().entity(pv.pendingEntityA))
                            {
                                if ((eA->kind == MxGcs::SketchEntityKind::Circle2D || eA->kind == MxGcs::SketchEntityKind::Arc2D) && !eA->subEntities.empty())
                                {
                                    const QVector2D ctr = sk->solver().getPoint2D(eA->subEntities[0]);
                                    appendLineSeg(gizmoLines, pl.toWorld(ctr), hovW, previewCol);
                                }
                                else if (eA->kind == MxGcs::SketchEntityKind::Line2D && eA->subEntities.size() >= 2)
                                {
                                    const QVector2D p0 = sk->solver().getPoint2D(eA->subEntities[0]);
                                    const QVector2D p1 = sk->solver().getPoint2D(eA->subEntities[1]);
                                    appendLineSeg(gizmoLines, pl.toWorld(p0), hovW, guideCol);
                                    appendLineSeg(gizmoLines, pl.toWorld(p1), hovW, guideCol);
                                }
                            }
                        }

                        if (pv.stepIndex >= 1)
                        {
                            const QVector3D a0W = pl.toWorld(pv.anchor0Uv);
                            append3DCrossMarker(gizmoLines, a0W, crossHalf * 0.7f, snapCol);

                            if (pv.activeTool == SketchDrawTool::DrawLine ||
                                (pv.activeTool == SketchDrawTool::DrawProfile && !pv.profileArcMode))
                            {
                                appendLineSeg(gizmoLines, a0W, hovW, previewCol);
                            }
                            else if (pv.activeTool == SketchDrawTool::DrawProfile && pv.profileArcMode)
                            {
                                const QVector2D chord = pv.hoverUv - pv.anchor0Uv;
                                const QVector2D tDir = pv.hasPrevTangent ? pv.prevTangentDir.normalized() : QVector2D(1.0f, 0.0f);
                                const QVector2D nDir(-tDir.y(), tDir.x());
                                const float denom = 2.0f * QVector2D::dotProduct(chord, nDir);
                                if (std::abs(denom) > 1.0e-3f && chord.length() > 0.2f)
                                {
                                    const float signedR = chord.lengthSquared() / denom;
                                    const float r = std::abs(signedR);
                                    const QVector2D ctr = pv.anchor0Uv + nDir * signedR;
                                    const QVector2D r0 = pv.anchor0Uv - ctr;
                                    const QVector2D r1 = pv.hoverUv   - ctr;
                                    const bool ccw = (r0.x() * tDir.y() - r0.y() * tDir.x()) >= 0.0f;
                                    float a0 = std::atan2(r0.y(), r0.x());
                                    float a1 = std::atan2(r1.y(), r1.x());
                                    if (ccw) { while (a1 <= a0) a1 += 6.283185307f; }
                                    else     { while (a1 >= a0) a1 -= 6.283185307f; }
                                    QVector3D prevP = a0W;
                                    for (int s = 1; s <= 96; ++s)
                                    {
                                        const float ang = a0 + (a1 - a0) * (float(s) / 96.0f);
                                        const QVector3D curP = pl.toWorld(ctr + QVector2D(r * std::cos(ang), r * std::sin(ang)));
                                        appendLineSeg(gizmoLines, prevP, curP, previewCol);
                                        prevP = curP;
                                    }
                                }
                                else
                                {
                                    appendLineSeg(gizmoLines, a0W, hovW, previewCol);
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::DrawRectangle)
                            {
                                const QVector3D c1 = pl.toWorld(QVector2D(pv.hoverUv.x(), pv.anchor0Uv.y()));
                                const QVector3D c3 = pl.toWorld(QVector2D(pv.anchor0Uv.x(), pv.hoverUv.y()));
                                appendLineSeg(gizmoLines, a0W, c1,   previewCol);
                                appendLineSeg(gizmoLines, c1,  hovW, previewCol);
                                appendLineSeg(gizmoLines, hovW, c3,  previewCol);
                                appendLineSeg(gizmoLines, c3,  a0W,  previewCol);
                            }
                            else if (pv.activeTool == SketchDrawTool::DrawCenterRect)
                            {
                                const float hw = std::abs(pv.hoverUv.x() - pv.anchor0Uv.x());
                                const float hh = std::abs(pv.hoverUv.y() - pv.anchor0Uv.y());
                                const QVector3D c0 = pl.toWorld(pv.anchor0Uv + QVector2D(-hw, -hh));
                                const QVector3D c1 = pl.toWorld(pv.anchor0Uv + QVector2D( hw, -hh));
                                const QVector3D c2 = pl.toWorld(pv.anchor0Uv + QVector2D( hw,  hh));
                                const QVector3D c3 = pl.toWorld(pv.anchor0Uv + QVector2D(-hw,  hh));
                                appendLineSeg(gizmoLines, c0, c1, previewCol);
                                appendLineSeg(gizmoLines, c1, c2, previewCol);
                                appendLineSeg(gizmoLines, c2, c3, previewCol);
                                appendLineSeg(gizmoLines, c3, c0, previewCol);
                                appendLineSeg(gizmoLines, c0, c2, guideCol);
                                appendLineSeg(gizmoLines, c1, c3, guideCol);
                            }
                            else if (pv.activeTool == SketchDrawTool::DrawCircle)
                            {
                                const float r = (pv.hoverUv - pv.anchor0Uv).length();
                                if (r > 1.0e-3f)
                                {
                                    appendLineSeg(gizmoLines, a0W, hovW, guideCol);
                                    append3DCircleRing(gizmoLines, a0W, pl.normal, r, previewCol);
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::DrawPolygon)
                            {
                                const QVector2D d = pv.hoverUv - pv.anchor0Uv;
                                const float r = d.length();
                                const int nSides = std::clamp(pv.polygonSides, 3, 24);
                                if (r > 1.0e-3f)
                                {
                                    const float rot = std::atan2(d.y(), d.x());
                                    QVector3D prevP = pl.toWorld(pv.anchor0Uv + QVector2D(r * std::cos(rot), r * std::sin(rot)));
                                    for (int s = 1; s <= nSides; ++s)
                                    {
                                        const float ang = rot + 6.283185307f * (float(s) / float(nSides));
                                        const QVector3D curP = pl.toWorld(pv.anchor0Uv + QVector2D(r * std::cos(ang), r * std::sin(ang)));
                                        appendLineSeg(gizmoLines, prevP, curP, previewCol);
                                        prevP = curP;
                                    }
                                    append3DCircleRing(gizmoLines, a0W, pl.normal, r, guideCol);
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::DrawSlot)
                            {
                                if (pv.stepIndex == 1)
                                {
                                    appendLineSeg(gizmoLines, a0W, hovW, guideCol);
                                }
                                else if (pv.stepIndex == 2)
                                {
                                    const QVector2D axis = pv.anchor1Uv - pv.anchor0Uv;
                                    const float axLen = axis.length();
                                    if (axLen > 0.2f)
                                    {
                                        const QVector2D dir = axis / axLen;
                                        const QVector2D nrm(-dir.y(), dir.x());
                                        const float r = std::max(1.0f, std::abs(QVector2D::dotProduct(pv.hoverUv - pv.anchor1Uv, nrm)));
                                        const QVector3D aT = pl.toWorld(pv.anchor0Uv + nrm * r);
                                        const QVector3D aB = pl.toWorld(pv.anchor0Uv - nrm * r);
                                        const QVector3D bT = pl.toWorld(pv.anchor1Uv + nrm * r);
                                        const QVector3D bB = pl.toWorld(pv.anchor1Uv - nrm * r);
                                        appendLineSeg(gizmoLines, a0W, pl.toWorld(pv.anchor1Uv), guideCol);
                                        appendLineSeg(gizmoLines, bT, aT, previewCol);
                                        appendLineSeg(gizmoLines, aB, bB, previewCol);
                                        const float baseAng = std::atan2(dir.y(), dir.x());
                                        QVector3D pPrevA = aT, pPrevB = bB;
                                        for (int s = 1; s <= 48; ++s)
                                        {
                                            const float angA = (baseAng + 1.5707963f) + 3.1415926f * (float(s) / 48.0f);
                                            const float angB = (baseAng - 1.5707963f) + 3.1415926f * (float(s) / 48.0f);
                                            const QVector3D curA = pl.toWorld(pv.anchor0Uv + QVector2D(r * std::cos(angA), r * std::sin(angA)));
                                            const QVector3D curB = pl.toWorld(pv.anchor1Uv + QVector2D(r * std::cos(angB), r * std::sin(angB)));
                                            appendLineSeg(gizmoLines, pPrevA, curA, previewCol);
                                            appendLineSeg(gizmoLines, pPrevB, curB, previewCol);
                                            pPrevA = curA; pPrevB = curB;
                                        }
                                    }
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::DrawEllipse)
                            {
                                if (pv.stepIndex == 1)
                                {
                                    appendLineSeg(gizmoLines, a0W, hovW, guideCol);
                                }
                                else if (pv.stepIndex == 2)
                                {
                                    const QVector2D majVec = pv.anchor1Uv - pv.anchor0Uv;
                                    const float a = majVec.length();
                                    if (a > 0.2f)
                                    {
                                        const QVector2D uMaj = majVec / a;
                                        const QVector2D uMin(-uMaj.y(), uMaj.x());
                                        const float b = std::max(0.5f, std::abs(QVector2D::dotProduct(pv.hoverUv - pv.anchor0Uv, uMin)));
                                        QVector3D prevP = pl.toWorld(pv.anchor0Uv + uMaj * a);
                                        for (int s = 1; s <= 128; ++s)
                                        {
                                            const float t = 6.283185307f * (float(s) / 128.0f);
                                            const QVector3D curP = pl.toWorld(pv.anchor0Uv + uMaj * (a * std::cos(t)) + uMin * (b * std::sin(t)));
                                            appendLineSeg(gizmoLines, prevP, curP, previewCol);
                                            prevP = curP;
                                        }
                                    }
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::Draw3PtCircle || pv.activeTool == SketchDrawTool::Draw3PtArc)
                            {
                                if (pv.stepIndex == 1)
                                {
                                    appendLineSeg(gizmoLines, a0W, hovW, guideCol);
                                }
                                else if (pv.stepIndex == 2)
                                {
                                    appendLineSeg(gizmoLines, a0W, pl.toWorld(pv.anchor1Uv), guideCol);
                                    appendLineSeg(gizmoLines, pl.toWorld(pv.anchor1Uv), hovW, previewCol);
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::DrawCenterArc)
                            {
                                if (pv.stepIndex == 1)
                                {
                                    const float r = (pv.hoverUv - pv.anchor0Uv).length();
                                    if (r > 1.0e-3f)
                                    {
                                        appendLineSeg(gizmoLines, a0W, hovW, previewCol);
                                        append3DCircleRing(gizmoLines, a0W, pl.normal, r, guideCol);
                                    }
                                }
                                else if (pv.stepIndex == 2)
                                {
                                    const QVector2D vStart = pv.anchor1Uv - pv.anchor0Uv;
                                    const QVector2D vEnd   = pv.hoverUv   - pv.anchor0Uv;
                                    const float r = vStart.length();
                                    if (r > 1.0e-3f && vEnd.lengthSquared() > 1.0e-6f)
                                    {
                                        float a0 = std::atan2(vStart.y(), vStart.x());
                                        float a1 = std::atan2(vEnd.y(),   vEnd.x());
                                        while (a1 <= a0) a1 += 6.283185307f;
                                        constexpr int kArcSegs = 96;
                                        QVector3D prevP = pl.toWorld(pv.anchor0Uv + QVector2D(r * std::cos(a0), r * std::sin(a0)));
                                        for (int s = 1; s <= kArcSegs; ++s)
                                        {
                                            const float ang = a0 + (a1 - a0) * (static_cast<float>(s) / kArcSegs);
                                            const QVector3D curP = pl.toWorld(pv.anchor0Uv + QVector2D(r * std::cos(ang), r * std::sin(ang)));
                                            appendLineSeg(gizmoLines, prevP, curP, previewCol);
                                            prevP = curP;
                                        }
                                        appendLineSeg(gizmoLines, a0W, pl.toWorld(pv.anchor1Uv), guideCol);
                                        appendLineSeg(gizmoLines, a0W, prevP, guideCol);
                                    }
                                }
                            }
                        }

                        if (pv.activeTool == SketchDrawTool::DrawSpline && !pv.waypointsUv.empty())
                        {
                            for (std::size_t i = 0; i + 1 < pv.waypointsUv.size(); ++i)
                                appendLineSeg(gizmoLines, pl.toWorld(pv.waypointsUv[i]), pl.toWorld(pv.waypointsUv[i + 1]), previewCol);
                            appendLineSeg(gizmoLines, pl.toWorld(pv.waypointsUv.back()), hovW, previewCol);
                        }
                    }
                    else
                    {
                        append3DCrossMarker(gizmoLines, pv.hoverWorld3D, crossHalf, snapCol);
                        if (!pv.waypoints3D.empty())
                        {
                            for (std::size_t i = 0; i + 1 < pv.waypoints3D.size(); ++i)
                                appendLineSeg(gizmoLines, pv.waypoints3D[i], pv.waypoints3D[i + 1], previewCol);
                            appendLineSeg(gizmoLines, pv.waypoints3D.back(), pv.hoverWorld3D, previewCol);
                        }
                    }
                }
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

            // 独立可视化基准构造图元（半透明天青基准平面边框 + 基准轴点划线 + 局部基准坐标系 RGB 三轴）
            if (!doc.datums().empty())
            {
                const uint32_t plnFillCol   = packAbgrColor(56, 189, 248, 38);
                const uint32_t plnBorderCol = packAbgrColor(14, 165, 233, 225);
                const uint32_t plnCornerCol = packAbgrColor(2, 132, 199, 255);
                const uint32_t plnCrossCol  = packAbgrColor(56, 189, 248, 120);
                const uint32_t axisCol      = packAbgrColor(245, 158, 11, 245);

                for (const auto& d : doc.datums())
                {
                    if (!d.visible)
                        continue;

                    if (d.kind == MxGeo::DatumKind::Plane)
                    {
                        const QVector3D O = d.originWorld;
                        const QVector3D X = d.xAxis.normalized();
                        const QVector3D Y = d.yAxis.normalized();
                        const QVector3D N = d.normalOrAxis.normalized();
                        const float hw = std::max(24.0f, d.halfWidthMm);
                        const float hh = std::max(18.0f, d.halfHeightMm);

                        const QVector3D c0 = O - X * hw - Y * hh;
                        const QVector3D c1 = O + X * hw - Y * hh;
                        const QVector3D c2 = O + X * hw + Y * hh;
                        const QVector3D c3 = O - X * hw + Y * hh;

                        sketchShadedTris.push_back({c0.x(), c0.y(), c0.z(), N.x(), N.y(), N.z(), plnFillCol, 0.0f, 0.0f});
                        sketchShadedTris.push_back({c1.x(), c1.y(), c1.z(), N.x(), N.y(), N.z(), plnFillCol, 0.0f, 0.0f});
                        sketchShadedTris.push_back({c2.x(), c2.y(), c2.z(), N.x(), N.y(), N.z(), plnFillCol, 0.0f, 0.0f});
                        sketchShadedTris.push_back({c0.x(), c0.y(), c0.z(), N.x(), N.y(), N.z(), plnFillCol, 0.0f, 0.0f});
                        sketchShadedTris.push_back({c2.x(), c2.y(), c2.z(), N.x(), N.y(), N.z(), plnFillCol, 0.0f, 0.0f});
                        sketchShadedTris.push_back({c3.x(), c3.y(), c3.z(), N.x(), N.y(), N.z(), plnFillCol, 0.0f, 0.0f});

                        appendLineSeg(gizmoLines, c0, c1, plnBorderCol);
                        appendLineSeg(gizmoLines, c1, c2, plnBorderCol);
                        appendLineSeg(gizmoLines, c2, c3, plnBorderCol);
                        appendLineSeg(gizmoLines, c3, c0, plnBorderCol);

                        // 中心正交参考十字线与法向指示短箭头
                        appendLineSeg(gizmoLines, O - X * (hw * 0.72f), O + X * (hw * 0.72f), plnCrossCol);
                        appendLineSeg(gizmoLines, O - Y * (hh * 0.72f), O + Y * (hh * 0.72f), plnCrossCol);
                        const float tick = std::min(hw, hh) * 0.22f;
                        appendLineSeg(gizmoLines, c0 + X * 1.2f + Y * 1.2f, c0 + X * tick + Y * 1.2f, plnCornerCol);
                        appendLineSeg(gizmoLines, c0 + X * 1.2f + Y * 1.2f, c0 + X * 1.2f + Y * tick, plnCornerCol);
                        appendLineSeg(gizmoLines, c2 - X * 1.2f - Y * 1.2f, c2 - X * tick - Y * 1.2f, plnCornerCol);
                        appendLineSeg(gizmoLines, c2 - X * 1.2f - Y * 1.2f, c2 - X * 1.2f - Y * tick, plnCornerCol);

                        const float nLen = std::max(worldPerPx * 26.0f, std::min(hw, hh) * 0.34f);
                        const float nRad = std::max(worldPerPx * 1.6f, nLen * 0.045f);
                        appendSolidConeArrow(gizmoTris, O, N, nLen, nRad, nLen * 0.30f, nRad * 2.5f, plnCornerCol);
                    }
                    else if (d.kind == MxGeo::DatumKind::Axis)
                    {
                        const QVector3D O = d.originWorld;
                        const QVector3D U = d.normalOrAxis.normalized();
                        const float halfL = std::max(36.0f, d.halfWidthMm);
                        // 分段长短点划线模拟工业基准中心轴
                        const int segs = 9;
                        const QVector3D pA = O - U * halfL;
                        const float step = (2.0f * halfL) / static_cast<float>(segs);
                        for (int k = 0; k < segs; ++k)
                        {
                            const QVector3D s0 = pA + U * (k * step + step * 0.08f);
                            const QVector3D s1 = pA + U * (k * step + step * 0.74f);
                            const QVector3D d0 = pA + U * (k * step + step * 0.84f);
                            const QVector3D d1 = pA + U * (k * step + step * 0.92f);
                            appendLineSeg(gizmoLines, s0, s1, axisCol);
                            appendLineSeg(gizmoLines, d0, d1, axisCol);
                        }
                        append3DCrossMarker(gizmoLines, O, std::max(worldPerPx * 5.0f, 2.5f), axisCol);
                        const float headLen = std::max(worldPerPx * 14.0f, halfL * 0.14f);
                        const float shaftR  = std::max(worldPerPx * 1.5f, headLen * 0.12f);
                        appendSolidConeArrow(gizmoTris, O + U * (halfL - headLen * 0.5f), U,
                                             headLen, shaftR, headLen * 0.75f, shaftR * 2.6f, axisCol);
                    }
                    else if (d.kind == MxGeo::DatumKind::Csys)
                    {
                        const QVector3D O = d.originWorld;
                        const QVector3D X = d.xAxis.normalized();
                        const QVector3D Y = d.yAxis.normalized();
                        const QVector3D Z = d.normalOrAxis.normalized();
                        const float L = std::max({24.0f, d.halfWidthMm, worldPerPx * 42.0f});
                        const float r = std::max(worldPerPx * 1.8f, L * 0.036f);
                        appendSolidConeArrow(gizmoTris, O, X, L, r, L * 0.26f, r * 2.4f, packAbgrColor(239, 68, 68, 250));
                        appendSolidConeArrow(gizmoTris, O, Y, L, r, L * 0.26f, r * 2.4f, packAbgrColor(34, 197, 94, 250));
                        appendSolidConeArrow(gizmoTris, O, Z, L, r, L * 0.26f, r * 2.4f, packAbgrColor(59, 130, 246, 250));
                    }
                }
            }

            // 特征实时半透明三维实体预览与可拖拽方向矢量圆锥手柄
            if (selection.featurePreview.active)
            {
                const auto& fp = selection.featurePreview;
                if (!fp.edgeLines.empty())
                    gizmoLines.insert(gizmoLines.end(), fp.edgeLines.begin(), fp.edgeLines.end());
                if (fp.showDirectionArrow && fp.arrowDirection.lengthSquared() > 1.0e-6f)
                {
                    const uint32_t arrowCol = fp.arrowHovered
                        ? packAbgrColor(250, 204, 21, 255)
                        : ((fp.booleanPreviewStyle == 1)
                            ? packAbgrColor(239, 68, 68, 245)
                            : packAbgrColor(14, 165, 233, 245));
                    const float len = std::max(fp.arrowLengthMm, worldPerPx * 46.0f);
                    const float shaftR = std::max(worldPerPx * (fp.arrowHovered ? 3.2f : 2.5f), len * 0.036f);
                    appendSolidConeArrow(gizmoTris, fp.arrowOrigin, fp.arrowDirection.normalized(),
                                         len, shaftR, len * 0.28f, shaftR * 2.6f, arrowCol);
                }
            }

            // 多体面板 1:1 原版 PartAABB 三维线框包围盒高亮（动作体红 255,0,0 / 基本体蓝 0,0,255 / 运动体橙 255,140,0 / 选中青蓝 0,150,255）
            if (!selection.partBoxHighlights.empty())
            {
                for (const auto& kvBox : selection.partBoxHighlights)
                {
                    const MxGeo::AssemblyNode* bn = doc.node(kvBox.first);
                    if (!bn || bn->isSubAssembly || !doc.isNodeEffectivelyVisible(bn->nodeId))
                        continue;
                    if (selection.postState && selection.postState->hiddenRigidNodeIds.count(bn->nodeId))
                        continue;
                    const auto* proto = doc.prototype(bn->protoId);
                    if (!proto || !proto->localBounds.isValid())
                        continue;

                    MxGeo::BBox3D wb;
                    wb.expandBox(proto->localBounds, resolveNodeWorldMatrix(bn->nodeId));
                    if (!wb.isValid())
                        continue;

                    const float pad = std::max(0.25f, wb.diagonal() * 0.006f);
                    const QVector3D mn = wb.minPt - QVector3D(pad, pad, pad);
                    const QVector3D mx = wb.maxPt + QVector3D(pad, pad, pad);
                    const QColor& bc = kvBox.second;
                    const uint32_t boxCol = packAbgrColor(
                        static_cast<uint8_t>(bc.red()),
                        static_cast<uint8_t>(bc.green()),
                        static_cast<uint8_t>(bc.blue()),
                        246);

                    const QVector3D c000(mn.x(), mn.y(), mn.z());
                    const QVector3D c100(mx.x(), mn.y(), mn.z());
                    const QVector3D c110(mx.x(), mx.y(), mn.z());
                    const QVector3D c010(mn.x(), mx.y(), mn.z());
                    const QVector3D c001(mn.x(), mn.y(), mx.z());
                    const QVector3D c101(mx.x(), mn.y(), mx.z());
                    const QVector3D c111(mx.x(), mx.y(), mx.z());
                    const QVector3D c011(mn.x(), mx.y(), mx.z());

                    appendLineSeg(gizmoLines, c000, c100, boxCol);
                    appendLineSeg(gizmoLines, c100, c110, boxCol);
                    appendLineSeg(gizmoLines, c110, c010, boxCol);
                    appendLineSeg(gizmoLines, c010, c000, boxCol);

                    appendLineSeg(gizmoLines, c001, c101, boxCol);
                    appendLineSeg(gizmoLines, c101, c111, boxCol);
                    appendLineSeg(gizmoLines, c111, c011, boxCol);
                    appendLineSeg(gizmoLines, c011, c001, boxCol);

                    appendLineSeg(gizmoLines, c000, c001, boxCol);
                    appendLineSeg(gizmoLines, c100, c101, boxCol);
                    appendLineSeg(gizmoLines, c110, c111, boxCol);
                    appendLineSeg(gizmoLines, c010, c011, boxCol);
                }
            }

            // 多体参数面板实时方向圆柱箭头标记（如三点力出发点->目标点绿色方向圆柱与传感器参考轴）
            if (!selection.transientDirectionMarkers.empty())
            {
                for (const auto& dm : selection.transientDirectionMarkers)
                {
                    const QVector3D delta = dm.worldEnd - dm.worldStart;
                    const float len = delta.length();
                    if (len < 1.0e-4f)
                        continue;
                    const uint32_t dCol = packAbgrColor(
                        static_cast<uint8_t>(dm.color.red()),
                        static_cast<uint8_t>(dm.color.green()),
                        static_cast<uint8_t>(dm.color.blue()),
                        242);
                    const float shaftR = std::clamp(worldPerPx * 2.2f, 0.45f, std::max(0.8f, len * 0.045f));
                    const float headL  = dm.drawArrowHead ? std::min(len * 0.30f, std::max(worldPerPx * 13.0f, shaftR * 3.5f)) : 0.0f;
                    const float headR  = dm.drawArrowHead ? (shaftR * 2.4f) : shaftR;
                    appendSolidConeArrow(gizmoTris, dm.worldStart, delta / len, len, shaftR, headL, headR, dCol);
                }
            }

            // 自定义旋转中心或实时旋转轴心三维十字准星与中心标记点
            const bool showOrbitPivotGlyph =
                (settings.rotationCenterMode == RotationCenterMode::CustomCenter && settings.hasCustomRotationCenter)
                || settings.orbitPivotIndicatorActive;
            const QVector3D orbitPivotGlyphPt =
                (settings.rotationCenterMode == RotationCenterMode::CustomCenter && settings.hasCustomRotationCenter)
                    ? settings.customRotationCenterWorld
                    : settings.activeOrbitPivotWorld;
            if (showOrbitPivotGlyph)
            {
                const float arm = std::max(worldPerPx * 11.5f, 0.25f);
                appendLineSeg(gizmoLines, orbitPivotGlyphPt - QVector3D(arm, 0.0f, 0.0f),
                              orbitPivotGlyphPt + QVector3D(arm, 0.0f, 0.0f), packAbgrColor(239, 68, 68, 242));
                appendLineSeg(gizmoLines, orbitPivotGlyphPt - QVector3D(0.0f, arm, 0.0f),
                              orbitPivotGlyphPt + QVector3D(0.0f, arm, 0.0f), packAbgrColor(16, 185, 129, 242));
                appendLineSeg(gizmoLines, orbitPivotGlyphPt - QVector3D(0.0f, 0.0f, arm),
                              orbitPivotGlyphPt + QVector3D(0.0f, 0.0f, arm), packAbgrColor(37, 99, 235, 242));
            }

            // 1:1 原版 mCommonShapeRender::appendPoint(..., size=10.0)：三维参考点采用纯净无遮挡 10px 屏幕圆盘，不叠加杂乱三维长十字丝以免干扰旋转副/矢量力符号
            if (!gizmoTris.empty() || !gizmoLines.empty() || !sketchShadedTris.empty()
                || !mbSymbolSolidTris.empty() || !mbSymbolWireLines.empty()
                || !selection.transientPointMarkers.empty()
                || selection.hasActivePickerPoint
                || showOrbitPivotGlyph
                || selection.featurePreview.hasSurface())
            {
                bgfx::setViewFrameBuffer(vGizmo, targets.targetFb);
                bgfx::setViewRect(vGizmo, 0, 0, vpW, vpH);
                // 仅清除深度缓冲使多体三维符号（对齐原版 _lineDepthState=false / _faceDepthState=false）、PartAABB 线框、草图与操纵器始终清晰透视呈现于实体与 OIT 半透明层之上
                bgfx::setViewClear(vGizmo, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
                bgfx::setViewTransform(vGizmo, viewMtx.constData(), projMtx.constData());
                bgfx::touch(vGizmo);

                QMatrix4x4 ident;
                const float white[4]  = {1.0f, 1.0f, 1.0f, 1.0f};
                const float noSec[4]  = {0.0f, 0.40f, 0.0f, 0.28f};
                const float zeroHl[4] = {0.0f, 0.0f, 0.0f, 0.0f};

                // 0) 先绘制 1:1 原版多体三维符号 0.85 半透明圆锥箭头面片与 2.0px 解析 SDF 抗锯齿线框（无实体深度遮挡，螺栓孔/套筒内部运动副与弹簧始终清晰锐利可见）
                if (!mbSymbolSolidTris.empty())
                {
                    const float symFaceFlags[4] = {eyePos.x(), eyePos.y(), eyePos.z(), 1.0f};
                    constexpr uint32_t kSymTriChunk = 54000;
                    for (uint32_t off = 0; off < static_cast<uint32_t>(mbSymbolSolidTris.size()); off += kSymTriChunk)
                    {
                        const uint32_t cnt = std::min(kSymTriChunk, static_cast<uint32_t>(mbSymbolSolidTris.size()) - off);
                        if (bgfx::getAvailTransientVertexBuffer(cnt, m_solidLayout) < cnt)
                            break;
                        bgfx::TransientVertexBuffer tvb{};
                        bgfx::allocTransientVertexBuffer(&tvb, cnt, m_solidLayout);
                        std::memcpy(tvb.data, mbSymbolSolidTris.data() + off, cnt * sizeof(MxGeo::RenderSolidVertex));

                        bgfx::setTransform(ident.constData());
                        bgfx::setVertexBuffer(0, &tvb, 0, cnt);
                        bgfx::setUniform(m_uBaseColor, white);
                        bgfx::setUniform(m_uCameraAndFlags, symFaceFlags);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, noSec);
                        bgfx::setUniform(m_uHighlightColor, zeroHl);
                        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                     | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                        bgfx::submit(vGizmo, m_progSolid);
                    }
                }
                if (mbSymbolWireLines.size() >= 2)
                {
                    std::vector<MxGeo::RenderSolidVertex> symRibbonTris;
                    // widthScale = 0.80f 对应 ~2.0px 屏幕空间解析抗锯齿线宽（1:1 对齐原版 sketchRender->DrawLine(..., 2.0f, -1.0f)）
                    appendSdfRibbonQuads(mbSymbolWireLines, symRibbonTris, 0.0f, 0.80f);
                    const float symSdfFlags[4] = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), 3.0f};
                    constexpr uint32_t kSymLineChunk = 54000;
                    for (uint32_t off = 0; off < static_cast<uint32_t>(symRibbonTris.size()); off += kSymLineChunk)
                    {
                        const uint32_t cnt = std::min(kSymLineChunk, static_cast<uint32_t>(symRibbonTris.size()) - off);
                        if (bgfx::getAvailTransientVertexBuffer(cnt, m_solidLayout) < cnt)
                            break;
                        bgfx::TransientVertexBuffer tvb{};
                        bgfx::allocTransientVertexBuffer(&tvb, cnt, m_solidLayout);
                        std::memcpy(tvb.data, symRibbonTris.data() + off, cnt * sizeof(MxGeo::RenderSolidVertex));

                        bgfx::setTransform(ident.constData());
                        bgfx::setVertexBuffer(0, &tvb, 0, cnt);
                        bgfx::setUniform(m_uBaseColor, white);
                        bgfx::setUniform(m_uCameraAndFlags, symSdfFlags);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, noSec);
                        bgfx::setUniform(m_uHighlightColor, zeroHl);
                        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                     | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                        bgfx::submit(vGizmo, m_progSolid);
                    }
                }

                // 先绘制二维草图闭合轮廓淡蓝半透明填充着色域（曲线带与尺寸标注随后叠在着色域之上）
                const uint32_t nSkTri = static_cast<uint32_t>(sketchShadedTris.size());
                if (nSkTri > 0 && bgfx::getAvailTransientVertexBuffer(nSkTri, m_solidLayout) >= nSkTri)
                {
                    bgfx::TransientVertexBuffer tvb{};
                    bgfx::allocTransientVertexBuffer(&tvb, nSkTri, m_solidLayout);
                    std::memcpy(tvb.data, sketchShadedTris.data(), nSkTri * sizeof(MxGeo::RenderSolidVertex));

                    const float unlitFlags[4] = {eyePos.x(), eyePos.y(), eyePos.z(), 1.0f};
                    bgfx::setTransform(ident.constData());
                    bgfx::setVertexBuffer(0, &tvb, 0, nSkTri);
                    bgfx::setUniform(m_uBaseColor, white);
                    bgfx::setUniform(m_uCameraAndFlags, unlitFlags);
                    bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                    bgfx::setUniform(m_uSectionStyle, noSec);
                    bgfx::setUniform(m_uHighlightColor, zeroHl);
                    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                 | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                    bgfx::submit(vGizmo, m_progSolid);
                }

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

                // 提交 NX 风格实时半透明特征预览实体（0=新建/合并翡翠青，1=减去切除珊瑚红，2=相交琥珀金）
                if (selection.featurePreview.hasSurface())
                {
                    const auto& pTris = selection.featurePreview.solidTris;
                    const int st = selection.featurePreview.booleanPreviewStyle;
                    float previewBase[4] = {0.10f, 0.78f, 0.68f, 0.52f};
                    float previewHl[4]   = {0.06f, 0.72f, 0.84f, 1.0f};
                    if (st == 1)
                    {
                        previewBase[0] = 0.95f; previewBase[1] = 0.30f; previewBase[2] = 0.28f; previewBase[3] = 0.52f;
                        previewHl[0]   = 0.96f; previewHl[1]   = 0.26f; previewHl[2]   = 0.24f;
                    }
                    else if (st == 2)
                    {
                        previewBase[0] = 0.96f; previewBase[1] = 0.68f; previewBase[2] = 0.14f; previewBase[3] = 0.54f;
                        previewHl[0]   = 0.96f; previewHl[1]   = 0.62f; previewHl[2]   = 0.08f;
                    }
                    const float camFlags[4] = {eyePos.x(), eyePos.y(), eyePos.z(), 0.0f};
                    if(st==3 || st==4) {
                        previewBase[0]=0.09f;previewBase[1]=0.58f;previewBase[2]=0.80f;previewBase[3]=0.34f;
                        previewHl[0]=0.05f;previewHl[1]=0.46f;previewHl[2]=0.80f;
                    }
                    const float pvSec[4]    = {0.0f, 0.40f, 0.55f, 0.25f};
                    if(const auto surface=selection.featurePreview.indexedSurface) {
                        if(m_surfaceSource.lock()!=surface) {
                            clearPreviewSurface();
                            m_previewVb=bgfx::createVertexBuffer(bgfx::copy(surface->vertices.data(),
                                uint32_t(surface->vertices.size()*sizeof(MxGeo::RenderSolidVertex))),m_solidLayout);
                            m_previewIb=bgfx::createIndexBuffer(bgfx::copy(surface->indices.data(),
                                uint32_t(surface->indices.size()*sizeof(uint32_t))),BGFX_BUFFER_INDEX32);
                            m_surfaceSource=surface;
                        }
                        if(bgfx::isValid(m_previewVb) && bgfx::isValid(m_previewIb)) {
                            previewBase[0]=.10f;previewBase[1]=.47f;previewBase[2]=.78f;
                            previewBase[3]=st==5?1.f:.28f;
                            previewHl[0]=.10f;previewHl[1]=.47f;previewHl[2]=.78f;
                            bgfx::setTransform(ident.constData());
                            bgfx::setVertexBuffer(0,m_previewVb);
                            bgfx::setIndexBuffer(m_previewIb);
                            bgfx::setUniform(m_uBaseColor,previewBase);
                            bgfx::setUniform(m_uCameraAndFlags,camFlags);
                            bgfx::setUniform(m_uSectionPlane,sectionPlaneVec);
                            bgfx::setUniform(m_uSectionStyle,pvSec);
                            bgfx::setUniform(m_uHighlightColor,previewHl);
                            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA
                                | BGFX_STATE_DEPTH_TEST_LEQUAL | (st==5?BGFX_STATE_WRITE_Z:BGFX_STATE_BLEND_ALPHA));
                            bgfx::submit(vGizmo,m_progSolid);
                        }
                    }
                    constexpr uint32_t kPvChunk = 54000;
                    for (uint32_t off = 0; off < static_cast<uint32_t>(pTris.size()); off += kPvChunk)
                    {
                        const uint32_t cnt = std::min(kPvChunk, static_cast<uint32_t>(pTris.size()) - off);
                        if (bgfx::getAvailTransientVertexBuffer(cnt, m_solidLayout) < cnt)
                            break;
                        bgfx::TransientVertexBuffer tvb{};
                        bgfx::allocTransientVertexBuffer(&tvb, cnt, m_solidLayout);
                        std::memcpy(tvb.data, pTris.data() + off, cnt * sizeof(MxGeo::RenderSolidVertex));

                        bgfx::setTransform(ident.constData());
                        bgfx::setVertexBuffer(0, &tvb, 0, cnt);
                        bgfx::setUniform(m_uBaseColor, previewBase);
                        bgfx::setUniform(m_uCameraAndFlags, camFlags);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, pvSec);
                        bgfx::setUniform(m_uHighlightColor, previewHl);
                        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                     | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                        bgfx::submit(vGizmo, m_progSolid);
                    }
                }

                const uint32_t nGzLine = static_cast<uint32_t>(gizmoLines.size());
                if (nGzLine >= 2 || !selection.transientPointMarkers.empty() || selection.hasActivePickerPoint)
                {
                    // 将所有草图图元、坐标轴、橡皮筋预览、PartAABB 线框与测距线扩展为解析屏幕空间 SDF 亚像素抗锯齿宽带 + 圆形抗锯齿参考点！
                    const QVector3D camRight = renderCam.rightDir();
                    const QVector3D camUp    = renderCam.upDir();

                    std::vector<MxGeo::RenderSolidVertex> ribbonTris;
                    std::vector<MxGeo::RenderSolidVertex> topPointDiscTris;
                    if (nGzLine >= 2)
                        appendSdfRibbonQuads(gizmoLines, ribbonTris, 0.0f, 1.0f);

                    const QVector3D dotTagNrm(0.0f, 0.0f, 1.0f);
                    auto pushBillboardDotTo = [&](std::vector<MxGeo::RenderSolidVertex>& dst,
                                                  const QVector3D& wp,
                                                  float coreRadiusPx,
                                                  uint32_t col) {
                        const float totalR  = coreRadiusPx + aaPadPxForRibbon;
                        const float uvScale = totalR / std::max(coreRadiusPx, 0.25f);
                        const QVector3D rx = camRight * (totalR * screenPxWorldForRibbon);
                        const QVector3D uy = camUp    * (totalR * screenPxWorldForRibbon);
                        const QVector3D c0 = wp - rx - uy;
                        const QVector3D c1 = wp + rx - uy;
                        const QVector3D c2 = wp + rx + uy;
                        const QVector3D c3 = wp - rx + uy;
                        const MxGeo::RenderSolidVertex s0{c0.x(), c0.y(), c0.z(), dotTagNrm.x(), dotTagNrm.y(), dotTagNrm.z(), col, -uvScale, -uvScale};
                        const MxGeo::RenderSolidVertex s1{c1.x(), c1.y(), c1.z(), dotTagNrm.x(), dotTagNrm.y(), dotTagNrm.z(), col,  uvScale, -uvScale};
                        const MxGeo::RenderSolidVertex s2{c2.x(), c2.y(), c2.z(), dotTagNrm.x(), dotTagNrm.y(), dotTagNrm.z(), col,  uvScale,  uvScale};
                        const MxGeo::RenderSolidVertex s3{c3.x(), c3.y(), c3.z(), dotTagNrm.x(), dotTagNrm.y(), dotTagNrm.z(), col, -uvScale,  uvScale};
                        dst.push_back(s0); dst.push_back(s1); dst.push_back(s2);
                        dst.push_back(s0); dst.push_back(s2); dst.push_back(s3);
                    };

                    // 1) 参数面板非激活/语义角色三维作用点圆盘（置顶无遮挡提交，杜绝三维方向圆柱末端切入圆盘边缘）
                    const uint32_t darkContrastRim = (curTheme == MxFunctions::UiPalette::Theme::Dark)
                        ? packAbgrColor(15, 23, 42, 235)
                        : packAbgrColor(30, 41, 59, 215);
                    const uint32_t whiteInnerRim = packAbgrColor(255, 255, 255, 248);
                    for (const auto& pm : selection.transientPointMarkers)
                    {
                        const float rPx = std::max(pm.radiusPx, 4.8f);
                        const uint32_t fillCol = packAbgrColor(
                            static_cast<uint8_t>(pm.color.red()),
                            static_cast<uint8_t>(pm.color.green()),
                            static_cast<uint8_t>(pm.color.blue()),
                            255);
                        pushBillboardDotTo(topPointDiscTris, pm.worldPos, rPx + 1.55f, darkContrastRim);
                        pushBillboardDotTo(topPointDiscTris, pm.worldPos, rPx + 0.85f, whiteInnerRim);
                        pushBillboardDotTo(topPointDiscTris, pm.worldPos, rPx,         fillCol);
                    }

                    // 2) 当前激活点拾取控件实时“拾取高亮”圆点（对齐原版 point_picker_preview UiPalette::primary() #1890FF，切换激活控件即刻跟随切换！）
                    if (selection.hasActivePickerPoint)
                    {
                        const QColor prim = MxFunctions::UiPalette::primary();
                        const uint32_t activePrimaryCol = packAbgrColor(
                            static_cast<uint8_t>(prim.red()),
                            static_cast<uint8_t>(prim.green()),
                            static_cast<uint8_t>(prim.blue()),
                            255);
                        const uint32_t activeHaloCol = packAbgrColor(
                            static_cast<uint8_t>(prim.red()),
                            static_cast<uint8_t>(prim.green()),
                            static_cast<uint8_t>(prim.blue()),
                            110);
                        pushBillboardDotTo(topPointDiscTris, selection.activePickerPointWorld, 7.6f, activeHaloCol);
                        pushBillboardDotTo(topPointDiscTris, selection.activePickerPointWorld, 6.2f, whiteInnerRim);
                        pushBillboardDotTo(topPointDiscTris, selection.activePickerPointWorld, 5.1f, activePrimaryCol);
                    }
                    if (showOrbitPivotGlyph)
                    {
                        pushBillboardDotTo(topPointDiscTris, orbitPivotGlyphPt, 5.6f, darkContrastRim);
                        pushBillboardDotTo(topPointDiscTris, orbitPivotGlyphPt, 4.6f, whiteInnerRim);
                        pushBillboardDotTo(topPointDiscTris, orbitPivotGlyphPt, 3.6f, packAbgrColor(245, 124, 0, 255));
                    }

                    // 为活动草图的每个控制点与圆心绘制丝滑抗锯齿圆形双层定位手柄 (v_worldNormal.z = 1.0)
                    if (selection.activeSketch && selection.activeSketch->isActiveInViewport())
                    {
                        const auto* sk = selection.activeSketch;
                        const uint32_t borderCol = (curTheme == MxFunctions::UiPalette::Theme::Dark)
                            ? packAbgrColor(15, 23, 42, 255)
                            : packAbgrColor(0, 64, 158, 255);
                        const uint32_t fillCol = (curTheme == MxFunctions::UiPalette::Theme::Dark)
                            ? packAbgrColor(125, 211, 252, 255)
                            : packAbgrColor(255, 255, 255, 255);

                        for (const auto& e : sk->solver().entities())
                        {
                            if (e.kind == MxGcs::SketchEntityKind::Point2D && !sk->is3DSketch())
                            {
                                const QVector3D wp = sk->sketchPlane().toWorld(sk->solver().getPoint2D(e.id));
                                pushBillboardDotTo(ribbonTris, wp, 3.2f, borderCol);
                                pushBillboardDotTo(ribbonTris, wp, 1.95f, fillCol);
                            }
                            else if (e.kind == MxGcs::SketchEntityKind::Point3D && sk->is3DSketch())
                            {
                                const QVector3D wp = sk->solver().getPoint3D(e.id);
                                pushBillboardDotTo(ribbonTris, wp, 3.2f, borderCol);
                                pushBillboardDotTo(ribbonTris, wp, 1.95f, fillCol);
                            }
                        }
                    }

                    const float sdfAaFlags[4] = {shaderEyePos.x(), shaderEyePos.y(), shaderEyePos.z(), 3.0f}; // mode=3: SDF sub-pixel AA
                    constexpr uint32_t kRibbonChunk = 54000; // 3 的整数倍
                    for (uint32_t off = 0; off < static_cast<uint32_t>(ribbonTris.size()); off += kRibbonChunk)
                    {
                        const uint32_t cnt = std::min(kRibbonChunk, static_cast<uint32_t>(ribbonTris.size()) - off);
                        if (bgfx::getAvailTransientVertexBuffer(cnt, m_solidLayout) < cnt)
                            break;
                        bgfx::TransientVertexBuffer tvb{};
                        bgfx::allocTransientVertexBuffer(&tvb, cnt, m_solidLayout);
                        std::memcpy(tvb.data, ribbonTris.data() + off, cnt * sizeof(MxGeo::RenderSolidVertex));

                        bgfx::setTransform(ident.constData());
                        bgfx::setVertexBuffer(0, &tvb, 0, cnt);
                        bgfx::setUniform(m_uBaseColor, white);
                        bgfx::setUniform(m_uCameraAndFlags, sdfAaFlags);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, noSec);
                        bgfx::setUniform(m_uHighlightColor, zeroHl);
                        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                     | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                        bgfx::submit(vGizmo, m_progSolid);
                    }

                    const uint32_t nTopDisc = static_cast<uint32_t>(topPointDiscTris.size());
                    if (nTopDisc > 0 && bgfx::getAvailTransientVertexBuffer(nTopDisc, m_solidLayout) >= nTopDisc)
                    {
                        bgfx::TransientVertexBuffer tvb{};
                        bgfx::allocTransientVertexBuffer(&tvb, nTopDisc, m_solidLayout);
                        std::memcpy(tvb.data, topPointDiscTris.data(), nTopDisc * sizeof(MxGeo::RenderSolidVertex));

                        bgfx::setTransform(ident.constData());
                        bgfx::setVertexBuffer(0, &tvb, 0, nTopDisc);
                        bgfx::setUniform(m_uBaseColor, white);
                        bgfx::setUniform(m_uCameraAndFlags, sdfAaFlags);
                        bgfx::setUniform(m_uSectionPlane, sectionPlaneVec);
                        bgfx::setUniform(m_uSectionStyle, noSec);
                        bgfx::setUniform(m_uHighlightColor, zeroHl);
                        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                                     | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
                        bgfx::submit(vGizmo, m_progSolid);
                    }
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

        // ================= View 6: 左下角交互式坐标轴与等轴测中心球 =================
        if (settings.showCoordTriad && vpW > 160 && vpH > 160)
        {
            int trXi = 0, trYi = 0, triadSizeI = 96;
            // 离屏导出采用双倍采样。保持轴标和屏幕拾取共用同一逻辑尺寸。
            const int renderScale = baseViewId >= 200 ? 2 : 1;
            computeCoordTriadMetrics(vpW/renderScale, vpH/renderScale, trXi, trYi, triadSizeI);
            trXi *= renderScale;
            trYi *= renderScale;
            triadSizeI *= renderScale;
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
            const uint32_t colX = (hov == TriadHitZone::PosX) ? packAbgrColor(255, 126, 92, 255) : packAbgrColor(247, 27, 26, 255);
            const uint32_t colY = (hov == TriadHitZone::PosY) ? packAbgrColor(82, 225, 99, 255) : packAbgrColor(0, 182, 19, 255);
            const uint32_t colZ = (hov == TriadHitZone::PosZ) ? packAbgrColor(65, 125, 255, 255) : packAbgrColor(24, 33, 218, 255);
            const uint32_t colIso = (hov == TriadHitZone::Isometric) ? packAbgrColor(67, 232, 235, 255) : packAbgrColor(0, 197, 196, 255);
            std::vector<MxGeo::RenderSolidVertex> triadTris;
            triadTris.reserve(2500);
            // 轴向投影与主相机一致。只显示三个正轴，反向通过 Ctrl 加单击访问。
            const auto axisArrow = [&](const QVector3D& dir, TriadHitZone zone, uint32_t color) {
                if (std::abs(QVector3D::dotProduct(dir,triadCam.forwardDir())) > 0.972f) return;
                appendSolidConeArrow(triadTris, {}, dir, .78f, hov == zone ? .046f : .033f,
                                     .33f, hov == zone ? .128f : .104f, color);
            };
            axisArrow({1,0,0},TriadHitZone::PosX,colX);
            axisArrow({0,1,0},TriadHitZone::PosY,colY);
            axisArrow({0,0,1},TriadHitZone::PosZ,colZ);
            appendSolidSphere(triadTris, {}, hov == TriadHitZone::Isometric ? .195f : .166f, colIso, 16, 24);

            // 字母在屏幕上保持正立。
            const QVector3D camR = triadCam.rightDir().normalized();
            const QVector3D camU = triadCam.upDir().normalized();
            const QVector3D faceN = (-triadCam.forwardDir()).normalized();
            auto appendBillboardGlyphStroke = [&](const QVector3D& p0,
                                                  const QVector3D& p1,
                                                  float halfWidth,
                                                  uint32_t abgr) {
                const QVector3D seg = p1 - p0;
                const float dx = QVector3D::dotProduct(seg, camR);
                const float dy = QVector3D::dotProduct(seg, camU);
                const float len = std::sqrt(dx * dx + dy * dy);
                if (len < 1.0e-5f)
                    return;
                const float nx = -dy / len;
                const float ny =  dx / len;
                const QVector3D perp = (camR * nx + camU * ny) * halfWidth;
                const QVector3D ext  = (camR * (dx / len) + camU * (dy / len)) * (halfWidth * 0.35f);
                const QVector3D a0 = p0 - ext - perp;
                const QVector3D a1 = p0 - ext + perp;
                const QVector3D b1 = p1 + ext + perp;
                const QVector3D b0 = p1 + ext - perp;
                auto pushTri = [&](const QVector3D& v0, const QVector3D& v1, const QVector3D& v2) {
                    triadTris.push_back({v0.x(), v0.y(), v0.z(), faceN.x(), faceN.y(), faceN.z(), abgr, 0, 0});
                    triadTris.push_back({v1.x(), v1.y(), v1.z(), faceN.x(), faceN.y(), faceN.z(), abgr, 0, 0});
                    triadTris.push_back({v2.x(), v2.y(), v2.z(), faceN.x(), faceN.y(), faceN.z(), abgr, 0, 0});
                };
                pushTri(a0, b0, b1);
                pushTri(a0, b1, a1);
                pushTri(a0, b1, b0);
                pushTri(a0, a1, b1);
            };

            const float ls = 0.174f;
            const float hw = 0.016f;
            if (std::abs(faceN.x()) <= .972f) {
                const QVector3D cx(1.37f, 0.0f, 0.0f);
                appendBillboardGlyphStroke(cx - camR * (ls * 0.88f) - camU * ls,
                                           cx + camR * (ls * 0.88f) + camU * ls, hw, colX);
                appendBillboardGlyphStroke(cx - camR * (ls * 0.88f) + camU * ls,
                                           cx + camR * (ls * 0.88f) - camU * ls, hw, colX);
            }
            if (std::abs(faceN.y()) <= .972f) {
                const QVector3D cy(0.0f, 1.37f, 0.0f);
                const QVector3D midY = cy - camU * (ls * 0.08f);
                appendBillboardGlyphStroke(cy - camR * (ls * 0.88f) + camU * ls, midY, hw, colY);
                appendBillboardGlyphStroke(cy + camR * (ls * 0.88f) + camU * ls, midY, hw, colY);
                appendBillboardGlyphStroke(midY, cy - camU * (ls * 1.08f), hw, colY);
            }
            if (std::abs(faceN.z()) <= .972f) {
                const QVector3D cz(0.0f, 0.0f, 1.37f);
                const QVector3D tl = cz - camR * (ls * 0.86f) + camU * ls;
                const QVector3D tr = cz + camR * (ls * 0.86f) + camU * ls;
                const QVector3D bl = cz - camR * (ls * 0.86f) - camU * ls;
                const QVector3D br = cz + camR * (ls * 0.86f) - camU * ls;
                appendBillboardGlyphStroke(tl, tr, hw, colZ);
                appendBillboardGlyphStroke(tr, bl, hw, colZ);
                appendBillboardGlyphStroke(bl, br, hw, colZ);
            }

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
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                             | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA);
                bgfx::submit(vTriad, m_progSolid);
            }

        }

        // ================= View 7: 左上角前后处理统一科学色标图例（含后处理动应力云图与前处理有限元网格质量云图） =================
        ContourLegendHudState activeLegendHud;
        if (selection.postState && selection.postState->legendHud.visible)
        {
            activeLegendHud = selection.postState->legendHud;
        }
        else if (settings.meshQualityColorMode && settings.showFiniteElementMesh)
        {
            double minQ = 1.0;
            double weightedSumQ = 0.0;
            uint64_t totalElems = 0;
            std::unordered_set<const MxMesh::PartMeshData*> countedMeshes;
            for (const MxGeo::AssemblyNode& n : doc.nodes())
            {
                if (n.isSubAssembly || n.protoId == 0 || !doc.isNodeEffectivelyVisible(n.nodeId))
                    continue;
                const MxMesh::PartMeshData* pm = selection.resolveMeshForNode(n.nodeId, n.protoId);
                if (!pm || !countedMeshes.insert(pm).second)
                    continue;
                const auto& rep = pm->report;
                const uint32_t eCnt = rep.tetCount > 0 ? rep.tetCount : (rep.triCount + rep.quadCount);
                if (eCnt == 0) continue;
                const double locMin = rep.tetCount > 0 ? rep.minTetMeanRatio : rep.minSurfaceQuality;
                const double locAvg = rep.tetCount > 0 ? rep.avgTetMeanRatio : rep.avgSurfaceQuality;
                minQ = std::min(minQ, locMin);
                weightedSumQ += locAvg * static_cast<double>(eCnt);
                totalElems += eCnt;
            }
            if (totalElems > 0)
            {
                const double avgQ = weightedSumQ / static_cast<double>(totalElems);
                activeLegendHud.visible = true;
                activeLegendHud.quantityTitle = QStringLiteral("单元雅可比均值比 η");
                activeLegendHud.unitText = QStringLiteral("0~1");
                activeLegendHud.timeStepBanner = QStringLiteral("平均 η: %1 | 总单元: %2")
                    .arg(avgQ, 0, 'f', 3).arg(totalElems);
                activeLegendHud.hotspotBanner = QStringLiteral("最差单元 η_min = %1").arg(minQ, 0, 'f', 3);
                activeLegendHud.minValue = 0.0f;
                activeLegendHud.maxValue = 1.0f;
                activeLegendHud.colormap = ContourColormapKind::MeshQuality;
                activeLegendHud.discreteBands = false;
                activeLegendHud.bandCount = 12;
            }
        }

        if (activeLegendHud.visible && vpW > 280 && vpH > 260)
        {
            const bool isDark = (curTheme == MxFunctions::UiPalette::Theme::Dark);
            syncHudLegendTexture(activeLegendHud, isDark, vpH);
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

        // ================= View 8: 二维草图抗锯齿尺寸胶丸 / 几何约束徽标 / 光标跟随动态框 / 三维特征手柄胶丸 =================
        {
            const bool isDark = (curTheme == MxFunctions::UiPalette::Theme::Dark);
            const float annotUiScale = (baseViewId >= 200) ? 2.0f : 1.0f;
            if (syncCanvasAnnotationTexture(renderCam, selection, isDark, vpW, vpH, worldPerPx, annotUiScale)
                && bgfx::isValid(m_canvasAnnotTex)
                && m_canvasAnnotRect.width() > 2 && m_canvasAnnotRect.height() > 2)
            {
                const int16_t ax = static_cast<int16_t>(m_canvasAnnotRect.x());
                const int16_t ay = static_cast<int16_t>(m_canvasAnnotRect.y());
                const uint16_t aw = static_cast<uint16_t>(m_canvasAnnotRect.width());
                const uint16_t ah = static_cast<uint16_t>(m_canvasAnnotRect.height());

                bgfx::setViewFrameBuffer(vCanvasAnnot, targets.targetFb);
                bgfx::setViewRect(vCanvasAnnot, ax, ay, aw, ah);
                bgfx::setViewClear(vCanvasAnnot, BGFX_CLEAR_NONE);

                submitFullscreenQuad(m_screenQuadLayout);
                const float hudParams[4] = {0.0f, 1.0f, 0.0f, 0.0f};
                bgfx::setTexture(0, m_sLogoTex, m_canvasAnnotTex);
                bgfx::setUniform(m_uLogoParams, hudParams);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A
                             | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA));
                bgfx::submit(vCanvasAnnot, m_progHudLogo);
            }
        }
    }

    void MxBgfxContext::ensurePickTargets(int minWidth, int minHeight)
    {
        const int targetW = std::max(minWidth,  64);
        const int targetH = std::max(minHeight, 64);
        if (targetW == m_pickRtWidth && targetH == m_pickRtHeight
            && bgfx::isValid(m_pickFb)
            && bgfx::isValid(m_pickFullReadback0)
            && bgfx::isValid(m_pickFullReadback1))
            return;

        destroyPickTargets();
        m_pickRtWidth  = targetW;
        m_pickRtHeight = targetH;

        const uint16_t w = static_cast<uint16_t>(m_pickRtWidth);
        const uint16_t h = static_cast<uint16_t>(m_pickRtHeight);
        m_pickIdTex0        = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT);
        m_pickIdTex1        = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT);
        m_pickDepthTex      = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::D24S8, BGFX_TEXTURE_RT);
        m_pickFullReadback0 = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
        m_pickFullReadback1 = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);

        bgfx::Attachment atts[3];
        atts[0].init(m_pickIdTex0,   bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        atts[1].init(m_pickIdTex1,   bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        atts[2].init(m_pickDepthTex, bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
        m_pickFb = bgfx::createFrameBuffer(3, atts, false);
    }

    void MxBgfxContext::destroyPickTargets()
    {
        if (bgfx::isValid(m_pickFb))            { bgfx::destroy(m_pickFb);            m_pickFb            = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_pickIdTex0))        { bgfx::destroy(m_pickIdTex0);        m_pickIdTex0        = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_pickIdTex1))        { bgfx::destroy(m_pickIdTex1);        m_pickIdTex1        = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_pickDepthTex))      { bgfx::destroy(m_pickDepthTex);      m_pickDepthTex      = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_pickFullReadback0)) { bgfx::destroy(m_pickFullReadback0); m_pickFullReadback0 = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_pickFullReadback1)) { bgfx::destroy(m_pickFullReadback1); m_pickFullReadback1 = BGFX_INVALID_HANDLE; }
        m_pickRtWidth = 0;
        m_pickRtHeight = 0;
        m_cachedPickHash = 0;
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

        MxCamera pickCam = camera;
        const MxGeo::BBox3D pickBounds = doc.computeSceneWorldBounds(settings.explosionFactor);
        if (pickBounds.isValid())
            pickCam.updateSceneBounds(pickBounds);

        const QMatrix4x4 viewMtx = pickCam.viewMatrix();
        const QMatrix4x4 projMtx = pickCam.projectionMatrix(viewportWidth, viewportHeight, m_homogeneousDepth);
        const QVector3D secN = settings.sectionNormal.normalized();

        // 计算全场景+相机状态 64-bit FNV-1a 精确签名：若相机、装配节点位姿、显隐、剖切与拾取模式未变，
        // 直接从 CPU L2 内存缓存以 O(1) (< 2 微秒、零 GPU 冲刷！) 切片读取 17x17 邻域 ID！
        uint64_t stateHash = 14695981039346656037ull;
        auto mixBytes = [&stateHash](const void* ptr, std::size_t len) {
            const auto* bytes = static_cast<const uint8_t*>(ptr);
            for (std::size_t i = 0; i < len; ++i)
            {
                stateHash ^= static_cast<uint64_t>(bytes[i]);
                stateHash *= 1099511628211ull;
            }
        };
        const uintptr_t docAddr = reinterpret_cast<uintptr_t>(&doc);
        const uint64_t  docRev  = doc.revision();
        const uint8_t   fltCode = static_cast<uint8_t>(filter);
        const uint8_t   secFlag = settings.sectionEnabled ? 1u : 0u;
        mixBytes(&docAddr, sizeof(docAddr));
        mixBytes(&docRev, sizeof(docRev));
        mixBytes(&viewportWidth, sizeof(viewportWidth));
        mixBytes(&viewportHeight, sizeof(viewportHeight));
        mixBytes(&fltCode, sizeof(fltCode));
        mixBytes(&secFlag, sizeof(secFlag));
        mixBytes(&settings.explosionFactor, sizeof(settings.explosionFactor));
        mixBytes(&secN, sizeof(secN));
        mixBytes(&settings.sectionOffset, sizeof(settings.sectionOffset));
        mixBytes(viewMtx.constData(), 16 * sizeof(float));
        mixBytes(projMtx.constData(), 16 * sizeof(float));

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
            const QMatrix4x4 wm = doc.effectiveWorldMatrix(n.nodeId, settings.explosionFactor);
            mixBytes(&n.nodeId, sizeof(n.nodeId));
            mixBytes(&n.protoId, sizeof(n.protoId));
            mixBytes(wm.constData(), 16 * sizeof(float));
            batches[n.protoId].push_back({n.nodeId, wm});
        }
        if (stateHash == 0)
            stateHash = 1;

        const std::size_t fullByteCount = static_cast<std::size_t>(viewportWidth) * static_cast<std::size_t>(viewportHeight) * 4u;
        const bool cacheHit = (m_cachedPickHash == stateHash)
                           && (m_cachedPickW == viewportWidth)
                           && (m_cachedPickH == viewportHeight)
                           && (m_cachedPickBuf0.size() == fullByteCount)
                           && (m_cachedPickBuf1.size() == fullByteCount);

        if (cacheHit)
        {
            ++m_pickCacheHits;
        }
        else
        {
            ++m_pickCacheMisses;
            ensurePickTargets(viewportWidth, viewportHeight);

            const bgfx::ViewId vPick = 240;
            const bgfx::ViewId vBlit = 241;
            float pNear = 0.5f, pFar = 1000.0f;
            pickCam.computeClipPlanes(pNear, pFar);
            const float pSlab    = std::max(pFar - pNear, 1.0f);
            const float pWpp     = std::max(pickCam.worldUnitsPerPixel(viewportHeight), 1.0e-5f);
            const float pRadius  = pickBounds.isValid() ? std::max(pickBounds.diagonal() * 0.5f, 1.0f) : std::max(pickCam.sceneRadius(), 10.0f);
            const float pRefZ    = std::clamp(pickCam.distance(), pNear, pFar);
            const float pNdcUnit = pickCam.isOrthographic()
                ? (1.0f / pSlab)
                : ((pFar / pSlab) * (pNear / std::max(pRefZ * pRefZ, 1.0e-4f)));
            const float pickSafeBias = std::clamp(std::min(0.05f * pWpp, pRadius * 0.0004f) * pNdcUnit * (m_homogeneousDepth ? 2.0f : 1.0f),
                                                  3.0e-6f, 3.5e-5f);

            const uint16_t uw = static_cast<uint16_t>(viewportWidth);
            const uint16_t uh = static_cast<uint16_t>(viewportHeight);
            bgfx::setViewFrameBuffer(vPick, m_pickFb);
            bgfx::setViewRect(vPick, 0, 0, uw, uh);
            bgfx::setViewScissor(vPick, 0, 0, 0, 0); // 关闭局部裁剪，单次绘制全视口 MRT ID 供后续无限次 O(1) 悬停命中！
            bgfx::setViewClear(vPick, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x00000000, 1.0f, 0);
            bgfx::setViewTransform(vPick, viewMtx.constData(), projMtx.constData());
            bgfx::touch(vPick);

            const float sectionPlaneVec[4] = {secN.x(), secN.y(), secN.z(), -settings.sectionOffset};
            const float sectionStyleVec[4] = {settings.sectionEnabled ? 1.0f : 0.0f, 0.42f, 0.0f, 0.0f};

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
                const uint64_t writeMask = (filter == PickFilterMode::EdgeOnly || filter == PickFilterMode::VertexOnly)
                    ? BGFX_STATE_WRITE_Z
                    : (BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z);
                bgfx::setState(writeMask | BGFX_STATE_DEPTH_TEST_LESS);
                bgfx::submit(vPick, m_progPickInstanced);
            }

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

                    const float pickEdgeEnt[4] = {0.0f, 0.0f, pickSafeBias, 1.0f};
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

            bgfx::setViewRect(vBlit, 0, 0, uw, uh);
            bgfx::TextureRegion src0, dst0, src1, dst1;
            src0.init(m_pickIdTex0, 0, 0, uw, uh);
            dst0.init(m_pickFullReadback0, 0, 0, uw, uh);
            src1.init(m_pickIdTex1, 0, 0, uw, uh);
            dst1.init(m_pickFullReadback1, 0, 0, uw, uh);
            bgfx::blit(vBlit, dst0, src0);
            bgfx::blit(vBlit, dst1, src1);

            m_cachedPickBuf0.resize(fullByteCount);
            m_cachedPickBuf1.resize(fullByteCount);
            bgfx::TextureRegion readReg0, readReg1;
            readReg0.init(m_pickFullReadback0);
            readReg1.init(m_pickFullReadback1);
            const uint32_t ready0 = bgfx::read(readReg0, m_cachedPickBuf0.data());
            const uint32_t ready1 = bgfx::read(readReg1, m_cachedPickBuf1.data());
            const uint32_t targetFrame = std::max(ready0, ready1);
            for (int guard = 0; guard < 4; ++guard)
            {
                if (bgfx::frame(BGFX_FRAME_FLUSH) >= targetFrame)
                    break;
            }
            m_cachedPickHash = stateHash;
            m_cachedPickW    = viewportWidth;
            m_cachedPickH    = viewportHeight;
        }

        // 从全视口 CPU 内存缓存中以 O(1) 提取光标周围 17x17 局部拾取窗口
        const int winW = std::min<int>(kPickWindowSize, viewportWidth);
        const int winH = std::min<int>(kPickWindowSize, viewportHeight);
        const int scX  = std::clamp(pixelX - kPickHalfRadius, 0, std::max(0, viewportWidth  - winW));
        const int scY  = std::clamp(pixelY - kPickHalfRadius, 0, std::max(0, viewportHeight - winH));
        const int centerLocalX = std::clamp(pixelX - scX, 0, winW - 1);
        const int centerLocalY = std::clamp(pixelY - scY, 0, winH - 1);

        std::array<uint8_t, kPickWindowSize * kPickWindowSize * 4> buf0{};
        std::array<uint8_t, kPickWindowSize * kPickWindowSize * 4> buf1{};
        const std::size_t rowStride = static_cast<std::size_t>(viewportWidth) * 4u;
        const std::size_t copyBytes = static_cast<std::size_t>(winW) * 4u;
        for (int row = 0; row < winH; ++row)
        {
            const std::size_t srcOff = static_cast<std::size_t>(scY + row) * rowStride + static_cast<std::size_t>(scX) * 4u;
            const std::size_t dstOff = static_cast<std::size_t>(row * kPickWindowSize) * 4u;
            std::memcpy(&buf0[dstOff], &m_cachedPickBuf0[srcOff], copyBytes);
            std::memcpy(&buf1[dstOff], &m_cachedPickBuf1[srcOff], copyBytes);
        }

        QVector3D rayOrig, rayDir;
        pickCam.screenRay(static_cast<float>(pixelX), static_cast<float>(pixelY),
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
                    if (!pickCam.worldToScreen(wp, viewportWidth, viewportHeight, sp, nullptr, m_homogeneousDepth))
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

    std::vector<MxGeo::SmartPickHit> MxBgfxContext::pickInRect(const MxGeo::MxAssemblyDocument& doc,
                                                               const MxCamera& camera,
                                                               const ViewportRenderSettings& settings,
                                                               PickFilterMode filter,
                                                               const QRect& physicalRect,
                                                               int viewportWidth,
                                                               int viewportHeight)
    {
        std::vector<MxGeo::SmartPickHit> results;
        if (!m_initialized || viewportWidth < 4 || viewportHeight < 4)
            return results;

        const QRect rect = physicalRect.normalized().intersected(QRect(0, 0, viewportWidth, viewportHeight));
        if (rect.width() < 2 || rect.height() < 2)
            return results;

        // 触发或直接命中全视口 MRT ID 缓存（单次渲染整张视口子拓扑 ID 缓冲）
        (void)pickAtPixel(doc, camera, settings, filter,
                          std::clamp(rect.center().x(), 0, viewportWidth - 1),
                          std::clamp(rect.center().y(), 0, viewportHeight - 1),
                          viewportWidth, viewportHeight);

        const std::size_t expectedBytes = static_cast<std::size_t>(viewportWidth) * static_cast<std::size_t>(viewportHeight) * 4u;
        if (m_cachedPickW != viewportWidth || m_cachedPickH != viewportHeight ||
            m_cachedPickBuf0.size() != expectedBytes || m_cachedPickBuf1.size() != expectedBytes)
        {
            return results;
        }

        MxCamera pickCam = camera;
        const MxGeo::BBox3D pickBounds = doc.computeSceneWorldBounds(settings.explosionFactor);
        if (pickBounds.isValid())
            pickCam.updateSceneBounds(pickBounds);
        const QVector3D secN = settings.sectionNormal.normalized();

        if (filter == PickFilterMode::VertexOnly)
        {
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
                    if (!pickCam.worldToScreen(wp, viewportWidth, viewportHeight, sp, nullptr, m_homogeneousDepth))
                        continue;
                    const int sx = static_cast<int>(std::lround(sp.x()));
                    const int sy = static_cast<int>(std::lround(sp.y()));
                    if (!rect.contains(sx, sy))
                        continue;
                    bool visibleNear = false;
                    for (int dy = -4; dy <= 4 && !visibleNear; ++dy)
                    {
                        const int yy = std::clamp(sy + dy, 0, viewportHeight - 1);
                        for (int dx = -4; dx <= 4; ++dx)
                        {
                            const int xx = std::clamp(sx + dx, 0, viewportWidth - 1);
                            const std::size_t off = (static_cast<std::size_t>(yy) * static_cast<std::size_t>(viewportWidth) + static_cast<std::size_t>(xx)) * 4u;
                            if (unpackId24(&m_cachedPickBuf0[off]) == n.nodeId)
                            {
                                visibleNear = true;
                                break;
                            }
                        }
                    }
                    if (visibleNear)
                    {
                        QVector3D rayO, rayD;
                        pickCam.screenRay(static_cast<float>(sx), static_cast<float>(sy),
                                          viewportWidth, viewportHeight, rayO, rayD, m_homogeneousDepth);
                        MxGeo::SmartPickHit h = doc.enrichGpuPickHit(
                            n.nodeId, MxGeo::TopoKind::Vertex, static_cast<uint32_t>(vi), rayO, rayD, settings.explosionFactor);
                        if (h.isValid())
                            results.push_back(std::move(h));
                    }
                }
            }
            return results;
        }

        struct CandidateHit
        {
            uint32_t nodeId = 0;
            MxGeo::TopoKind kind = MxGeo::TopoKind::Part;
            uint32_t subIdx = 1;
            int repX = 0;
            int repY = 0;
        };
        std::vector<CandidateHit> ordered;
        std::unordered_map<uint64_t, std::size_t> seen;
        const int step = (rect.width() * rect.height() > 360000 && filter != PickFilterMode::EdgeOnly) ? 2 : 1;

        for (int y = rect.top(); y <= rect.bottom(); y += step)
        {
            const std::size_t rowOff = static_cast<std::size_t>(y) * static_cast<std::size_t>(viewportWidth) * 4u;
            for (int x = rect.left(); x <= rect.right(); x += step)
            {
                const std::size_t off = rowOff + static_cast<std::size_t>(x) * 4u;
                const uint32_t instId  = unpackId24(&m_cachedPickBuf0[off]);
                const uint32_t subCode = unpackId24(&m_cachedPickBuf1[off]);
                if (instId == 0 || subCode == 0)
                    continue;

                MxGeo::TopoKind kind = MxGeo::TopoKind::None;
                uint32_t subIdx = 0;
                MxGeo::decodeSubShapeCode(subCode, kind, subIdx);

                MxGeo::TopoKind outKind = MxGeo::TopoKind::None;
                uint32_t outSub = 0;
                if (filter == PickFilterMode::PartOnly || filter == PickFilterMode::SmartAll)
                {
                    outKind = MxGeo::TopoKind::Part;
                    outSub  = 1;
                }
                else if (filter == PickFilterMode::FaceOnly && kind == MxGeo::TopoKind::Face)
                {
                    outKind = MxGeo::TopoKind::Face;
                    outSub  = subIdx;
                }
                else if (filter == PickFilterMode::EdgeOnly && kind == MxGeo::TopoKind::Edge)
                {
                    outKind = MxGeo::TopoKind::Edge;
                    outSub  = subIdx;
                }
                if (outKind == MxGeo::TopoKind::None)
                    continue;

                const uint64_t key = (static_cast<uint64_t>(instId) << 32) | static_cast<uint64_t>(outSub);
                if (seen.find(key) == seen.end())
                {
                    seen.emplace(key, ordered.size());
                    ordered.push_back({instId, outKind, outSub, x, y});
                }
            }
        }

        results.reserve(ordered.size());
        for (const CandidateHit& c : ordered)
        {
            QVector3D rayO, rayD;
            pickCam.screenRay(static_cast<float>(c.repX), static_cast<float>(c.repY),
                              viewportWidth, viewportHeight, rayO, rayD, m_homogeneousDepth);
            MxGeo::SmartPickHit h = doc.enrichGpuPickHit(
                c.nodeId, c.kind, c.subIdx, rayO, rayD, settings.explosionFactor);
            if (h.isValid())
                results.push_back(std::move(h));
        }
        return results;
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
        const bgfx::ViewId blitView = 230;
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

        const std::array<Candidate, 4> cands = {{
            {TriadHitZone::Isometric, {}, {}, .073f},
            {TriadHitZone::PosX, {0.28f,0,0}, {1.38f,0,0}, .06f},
            {TriadHitZone::PosY, {0,0.28f,0}, {0,1.38f,0}, .06f},
            {TriadHitZone::PosZ, {0,0,0.28f}, {0,0,1.38f}, .06f}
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

            if (c.zone != TriadHitZone::Isometric &&
                std::abs(QVector3D::dotProduct(c.anchorB.normalized(),triadCam.forwardDir())) > .972f) continue;
            const float tolPx = std::max(7.0f, static_cast<float>(trSize) * c.tolFactor);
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
