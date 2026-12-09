#pragma execution_character_set("utf-8")

#include "MotionMediaExporter.h"

#include "MotionUiHelpers.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMRendWidget.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageWriter>
#include <QLabel>
#include <QLineEdit>
#include <QOpenGLWidget>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QProgressDialog>
#include <QPushButton>
#include <QSpinBox>
#include <QSvgGenerator>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#endif

namespace MxMotionExt
{
    namespace
    {
        void notifyOutputMessage(const QString& msg, bool isError = false)
        {
            if (auto* sig = MxFunctions::mGlobalSignals::getInstance())
                sig->outputMessageSig(isError ? 2 : 0, msg, isError);
        }

        bool isSilentUiMode()
        {
            return qApp && qApp->property("mxmotion_silent_ui").toBool();
        }

        // =====================================================================
        // 1) 自包含 GIF89a + 可变长 12-bit LZW + 有序抖动 256 色调色板动画编码器
        //    （零外部依赖，可直接生成插入 Word / PPT / 网页的高清流畅动态云图与机构动图）
        // =====================================================================
        struct GifPalette256
        {
            // 6(R) x 7(G) x 6(B) = 252 色均匀感知色立方 + 4 个精确灰度锚点 = 256 色
            std::array<std::uint8_t, 256 * 3> rgb{};

            GifPalette256()
            {
                int idx = 0;
                for (int r = 0; r < 6; ++r)
                {
                    const std::uint8_t rv = static_cast<std::uint8_t>((r * 255 + 2) / 5);
                    for (int g = 0; g < 7; ++g)
                    {
                        const std::uint8_t gv = static_cast<std::uint8_t>((g * 255 + 3) / 6);
                        for (int b = 0; b < 6; ++b)
                        {
                            const std::uint8_t bv = static_cast<std::uint8_t>((b * 255 + 2) / 5);
                            rgb[static_cast<std::size_t>(idx * 3)] = rv;
                            rgb[static_cast<std::size_t>(idx * 3 + 1)] = gv;
                            rgb[static_cast<std::size_t>(idx * 3 + 2)] = bv;
                            ++idx;
                        }
                    }
                }
                const std::uint8_t greys[4] = {32, 96, 160, 224};
                for (int k = 0; k < 4 && idx < 256; ++k, ++idx)
                {
                    rgb[static_cast<std::size_t>(idx * 3)] = greys[k];
                    rgb[static_cast<std::size_t>(idx * 3 + 1)] = greys[k];
                    rgb[static_cast<std::size_t>(idx * 3 + 2)] = greys[k];
                }
            }

            std::uint8_t mapPixelDithered(int r, int g, int b, int x, int y) const
            {
                // 2x2 Bayer 微幅有序抖动：消除彩虹应力云图与浅色视口渐变背景的色带断层
                static constexpr int kBayer2x2[2][2] = {{-6, 2}, {6, -2}};
                const int d = kBayer2x2[y & 1][x & 1];
                const int rc = std::clamp(r + d, 0, 255);
                const int gc = std::clamp(g + (d * 5) / 6, 0, 255);
                const int bc = std::clamp(b + d, 0, 255);
                const int ri = (rc * 5 + 127) / 255;
                const int gi = (gc * 6 + 127) / 255;
                const int bi = (bc * 5 + 127) / 255;
                return static_cast<std::uint8_t>((ri * 7 + gi) * 6 + bi);
            }
        };

        void lzwEncodeGifFrame(const std::vector<std::uint8_t>& indices, QByteArray& outSubBlocks)
        {
            constexpr int kMinCodeSize = 8;
            constexpr int kClearCode = 256;
            constexpr int kEoiCode = 257;
            constexpr int kMaxCode = 4095;

            outSubBlocks.append(static_cast<char>(kMinCodeSize));

            QByteArray rawBytes;
            rawBytes.reserve(static_cast<int>(indices.size() / 2 + 64));

            std::uint32_t bitBuf = 0;
            int bitCount = 0;
            auto emitCode = [&](int code, int codeBits) {
                bitBuf |= (static_cast<std::uint32_t>(code) << bitCount);
                bitCount += codeBits;
                while (bitCount >= 8)
                {
                    rawBytes.append(static_cast<char>(bitBuf & 0xFFu));
                    bitBuf >>= 8;
                    bitCount -= 8;
                }
            };

            // 扁平直接寻址 LZW 字典表：4096 * 256 * 2 bytes = 2 MB 栈外复用缓冲，O(1) 零哈希冲突
            std::vector<std::int16_t> nextTable(4096 * 256, -1);
            int codeSize = kMinCodeSize + 1; // 9 bits
            int nextCode = 258;

            auto resetDict = [&]() {
                std::fill(nextTable.begin(), nextTable.end(), static_cast<std::int16_t>(-1));
                codeSize = kMinCodeSize + 1;
                nextCode = 258;
            };

            emitCode(kClearCode, codeSize);
            if (!indices.empty())
            {
                int prefix = indices[0];
                for (std::size_t i = 1; i < indices.size(); ++i)
                {
                    const int k = indices[i];
                    const std::size_t slot = static_cast<std::size_t>(prefix) * 256u + static_cast<std::size_t>(k);
                    const std::int16_t hit = nextTable[slot];
                    if (hit >= 0)
                    {
                        prefix = hit;
                    }
                    else
                    {
                        emitCode(prefix, codeSize);
                        if (nextCode <= kMaxCode)
                        {
                            nextTable[slot] = static_cast<std::int16_t>(nextCode);
                            if (nextCode == (1 << codeSize) && codeSize < 12)
                                ++codeSize;
                            ++nextCode;
                        }
                        else
                        {
                            emitCode(kClearCode, codeSize);
                            resetDict();
                        }
                        prefix = k;
                    }
                }
                emitCode(prefix, codeSize);
            }
            emitCode(kEoiCode, codeSize);
            if (bitCount > 0)
                rawBytes.append(static_cast<char>(bitBuf & 0xFFu));

            // 按 GIF 标准拆分为最长 255 字节的 Data Sub-blocks，以 0x00 块结尾
            int pos = 0;
            const int total = rawBytes.size();
            while (pos < total)
            {
                const int chunk = std::min(255, total - pos);
                outSubBlocks.append(static_cast<char>(chunk));
                outSubBlocks.append(rawBytes.constData() + pos, chunk);
                pos += chunk;
            }
            outSubBlocks.append('\0');
        }

        bool writeAnimatedGifFile(
            const QString& filePath,
            const QVector<QImage>& frames,
            int fps,
            QString* outError)
        {
            if (frames.isEmpty())
            {
                if (outError) *outError = QStringLiteral("没有可导出的动画帧数据。");
                return false;
            }
            const QSize baseSize = frames.first().size();
            const int w = std::clamp(baseSize.width(), 16, 4096);
            const int h = std::clamp(baseSize.height(), 16, 4096);

            QDir().mkpath(QFileInfo(filePath).absolutePath());
            QFile file(filePath);
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                if (outError) *outError = QStringLiteral("无法创建 GIF 文件：%1").arg(filePath);
                return false;
            }

            const GifPalette256 pal;
            auto putLE16 = [&](std::uint16_t v) {
                const char b[2] = {static_cast<char>(v & 0xFFu), static_cast<char>((v >> 8) & 0xFFu)};
                file.write(b, 2);
            };

            // GIF89a Header + Logical Screen Descriptor (Global Color Table 256 colors: 0xF7)
            file.write("GIF89a", 6);
            putLE16(static_cast<std::uint16_t>(w));
            putLE16(static_cast<std::uint16_t>(h));
            const char lsd[3] = {static_cast<char>(0xF7), 0x00, 0x00};
            file.write(lsd, 3);
            file.write(reinterpret_cast<const char*>(pal.rgb.data()), static_cast<qint64>(pal.rgb.size()));

            // Netscape 2.0 Infinite Loop Application Extension
            const unsigned char loopExt[19] = {
                0x21, 0xFF, 0x0B,
                'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0',
                0x03, 0x01, 0x00, 0x00, 0x00
            };
            file.write(reinterpret_cast<const char*>(loopExt), 19);

            const int safeFps = std::clamp(fps, 1, 50);
            // GIF 帧延时单位为 1/100 秒；使用累积余数法消除 30fps (3.33cs) 等非整除帧率的时间漂移
            double accumCs = 0.0;
            const double exactStepCs = 100.0 / static_cast<double>(safeFps);

            std::vector<std::uint8_t> indexedPixels(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
            QByteArray frameBlock;

            for (int fi = 0; fi < frames.size(); ++fi)
            {
                QImage img = frames[fi];
                if (img.size() != QSize(w, h))
                    img = img.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                img = img.convertToFormat(QImage::Format_RGB32);

                for (int y = 0; y < h; ++y)
                {
                    const QRgb* scan = reinterpret_cast<const QRgb*>(img.constScanLine(y));
                    std::uint8_t* dst = indexedPixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
                    for (int x = 0; x < w; ++x)
                    {
                        const QRgb px = scan[x];
                        dst[x] = pal.mapPixelDithered(qRed(px), qGreen(px), qBlue(px), x, y);
                    }
                }

                const double targetCs = (fi + 1) * exactStepCs;
                int delayCs = std::max(2, static_cast<int>(std::lround(targetCs - accumCs)));
                accumCs += delayCs;

                // Graphic Control Extension
                const unsigned char gce[8] = {
                    0x21, 0xF9, 0x04, 0x04,
                    static_cast<unsigned char>(delayCs & 0xFF),
                    static_cast<unsigned char>((delayCs >> 8) & 0xFF),
                    0x00, 0x00
                };
                file.write(reinterpret_cast<const char*>(gce), 8);

                // Image Descriptor
                file.putChar(0x2C);
                putLE16(0);
                putLE16(0);
                putLE16(static_cast<std::uint16_t>(w));
                putLE16(static_cast<std::uint16_t>(h));
                file.putChar(0x00);

                frameBlock.clear();
                lzwEncodeGifFrame(indexedPixels, frameBlock);
                if (file.write(frameBlock) != frameBlock.size())
                {
                    if (outError) *outError = QStringLiteral("写入 GIF 帧数据失败（磁盘空间可能不足）。");
                    return false;
                }
            }

            file.putChar(0x3B); // GIF Trailer
            file.close();
            return true;
        }

        // =====================================================================
        // 2) 自包含标准未压缩 RIFF AVI (BGR24 DIB) 视频编码器
        //    （零编解码器依赖，在无解码包的内网 Win7 / PowerPoint 中 100% 原生直放）
        // =====================================================================
        bool writeUncompressedAviFile(
            const QString& filePath,
            const QVector<QImage>& frames,
            int fps,
            QString* outError)
        {
            if (frames.isEmpty())
            {
                if (outError) *outError = QStringLiteral("没有可导出的动画帧数据。");
                return false;
            }
            const int w = std::max(16, frames.first().width() & ~1);
            const int h = std::max(16, frames.first().height() & ~1);
            const int safeFps = std::clamp(fps, 1, 60);
            const std::uint32_t rowStride = static_cast<std::uint32_t>((w * 3 + 3) & ~3);
            const std::uint32_t frameBytes = rowStride * static_cast<std::uint32_t>(h);
            const std::uint32_t nFrames = static_cast<std::uint32_t>(frames.size());

            // 检查 32 位标准 RIFF 2GB 上限，超限时提示改用 MP4 (H.264)
            const std::uint64_t estimatedTotal =
                512ull + static_cast<std::uint64_t>(nFrames) * (static_cast<std::uint64_t>(frameBytes) + 24ull);
            if (estimatedTotal >= 0x7FFF0000ull)
            {
                if (outError)
                {
                    *outError = QStringLiteral("无损 AVI 预计体积超过 2 GB，请改选 MP4 (H.264) 格式或适当减少导出帧数/分辨率。");
                }
                return false;
            }

            QDir().mkpath(QFileInfo(filePath).absolutePath());
            QFile file(filePath);
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                if (outError) *outError = QStringLiteral("无法创建 AVI 文件：%1").arg(filePath);
                return false;
            }

            QDataStream ds(&file);
            ds.setByteOrder(QDataStream::LittleEndian);

            auto writeTag = [&](const char tag[4]) { file.write(tag, 4); };
            auto writeU32 = [&](std::uint32_t v) { ds << v; };
            auto writeU16 = [&](std::uint16_t v) { ds << v; };

            const std::uint32_t microSecPerFrame = static_cast<std::uint32_t>(1000000 / safeFps);
            const std::uint32_t moviDataBytes = 4u + nFrames * (8u + frameBytes);
            const std::uint32_t idx1Bytes = nFrames * 16u;
            // hdrl 固定结构大小: 4('hdrl') + (8+56 avih) + (8 + 4('strl') + (8+56 strh) + (8+40 strf)) = 192 bytes
            constexpr std::uint32_t kHdrlSize = 192u;
            const std::uint32_t riffSize = 4u + (8u + kHdrlSize) + (8u + moviDataBytes) + (8u + idx1Bytes);

            writeTag("RIFF");
            writeU32(riffSize);
            writeTag("AVI ");

            writeTag("LIST");
            writeU32(kHdrlSize);
            writeTag("hdrl");

            // avih (56 bytes)
            writeTag("avih");
            writeU32(56u);
            writeU32(microSecPerFrame);
            writeU32(frameBytes * static_cast<std::uint32_t>(safeFps)); // dwMaxBytesPerSec
            writeU32(0u);                                               // dwPaddingGranularity
            writeU32(0x10u);                                            // AVIF_HASINDEX
            writeU32(nFrames);
            writeU32(0u);                                               // dwInitialFrames
            writeU32(1u);                                               // dwStreams
            writeU32(frameBytes);                                       // dwSuggestedBufferSize
            writeU32(static_cast<std::uint32_t>(w));
            writeU32(static_cast<std::uint32_t>(h));
            writeU32(0u); writeU32(0u); writeU32(0u); writeU32(0u);     // dwReserved[4]

            // LIST strl (116 bytes)
            writeTag("LIST");
            writeU32(116u);
            writeTag("strl");

            // strh (56 bytes)
            writeTag("strh");
            writeU32(56u);
            writeTag("vids");
            writeU32(0u); // BI_RGB uncompressed
            writeU32(0u); // dwFlags
            writeU16(0u); // wPriority
            writeU16(0u); // wLanguage
            writeU32(0u); // dwInitialFrames
            writeU32(1u); // dwScale
            writeU32(static_cast<std::uint32_t>(safeFps)); // dwRate
            writeU32(0u); // dwStart
            writeU32(nFrames); // dwLength
            writeU32(frameBytes); // dwSuggestedBufferSize
            writeU32(10000u); // dwQuality
            writeU32(0u); // dwSampleSize
            writeU16(0u); writeU16(0u);
            writeU16(static_cast<std::uint16_t>(w));
            writeU16(static_cast<std::uint16_t>(h));

            // strf BITMAPINFOHEADER (40 bytes)
            writeTag("strf");
            writeU32(40u);
            writeU32(40u); // biSize
            ds << static_cast<std::int32_t>(w);
            ds << static_cast<std::int32_t>(h); // positive = bottom-up DIB
            writeU16(1u);  // biPlanes
            writeU16(24u); // biBitCount (BGR24)
            writeU32(0u);  // BI_RGB
            writeU32(frameBytes);
            writeU32(0u); writeU32(0u); writeU32(0u); writeU32(0u);

            // LIST movi
            writeTag("LIST");
            writeU32(moviDataBytes);
            writeTag("movi");

            std::vector<std::uint8_t> rowBuf(rowStride, 0);
            for (int fi = 0; fi < frames.size(); ++fi)
            {
                QImage img = frames[fi];
                if (img.size() != QSize(w, h))
                    img = img.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                img = img.convertToFormat(QImage::Format_RGB32);

                writeTag("00dc");
                writeU32(frameBytes);

                // Bottom-up DIB scanlines (y = h - 1 down to 0)
                for (int y = h - 1; y >= 0; --y)
                {
                    const QRgb* scan = reinterpret_cast<const QRgb*>(img.constScanLine(y));
                    std::uint8_t* dst = rowBuf.data();
                    for (int x = 0; x < w; ++x)
                    {
                        const QRgb px = scan[x];
                        dst[3 * x]     = static_cast<std::uint8_t>(qBlue(px));
                        dst[3 * x + 1] = static_cast<std::uint8_t>(qGreen(px));
                        dst[3 * x + 2] = static_cast<std::uint8_t>(qRed(px));
                    }
                    if (file.write(reinterpret_cast<const char*>(rowBuf.data()), rowStride) != rowStride)
                    {
                        if (outError) *outError = QStringLiteral("写入 AVI 视频帧失败。");
                        return false;
                    }
                }
            }

            // idx1 chunk
            writeTag("idx1");
            writeU32(idx1Bytes);
            std::uint32_t offsetInMovi = 4u;
            for (std::uint32_t fi = 0; fi < nFrames; ++fi)
            {
                writeTag("00dc");
                writeU32(0x10u); // AVIIF_KEYFRAME
                writeU32(offsetInMovi);
                writeU32(frameBytes);
                offsetInMovi += 8u + frameBytes;
            }

            file.close();
            return true;
        }

        // =====================================================================
        // 3) 动态加载 Windows Media Foundation H.264 (.mp4) 硬件/系统原生编码器
        //    （不引入任何静态 DLL 导入表项，100% 兼容精简版 Win7 SP1 / Win10 / Win11）
        // =====================================================================
#ifdef _WIN32
        bool writeMp4ViaDynamicMediaFoundation(
            const QString& filePath,
            const QVector<QImage>& frames,
            int fps,
            QString* outError)
        {
            if (frames.isEmpty())
            {
                if (outError) *outError = QStringLiteral("没有可导出的动画帧数据。");
                return false;
            }

            HMODULE hMfPlat = LoadLibraryW(L"mfplat.dll");
            HMODULE hMfRw = LoadLibraryW(L"mfreadwrite.dll");
            if (!hMfPlat || !hMfRw)
            {
                if (hMfRw) FreeLibrary(hMfRw);
                if (hMfPlat) FreeLibrary(hMfPlat);
                if (outError)
                {
                    *outError = QStringLiteral("当前操作系统未安装 Windows Media Foundation 组件（如精简版 Server 系统），请改选 AVI 或 GIF 格式导出。");
                }
                return false;
            }

            using PFN_MFStartup = HRESULT(STDAPICALLTYPE*)(ULONG, DWORD);
            using PFN_MFShutdown = HRESULT(STDAPICALLTYPE*)();
            using PFN_MFCreateMediaType = HRESULT(STDAPICALLTYPE*)(IMFMediaType**);
            using PFN_MFCreateMemoryBuffer = HRESULT(STDAPICALLTYPE*)(DWORD, IMFMediaBuffer**);
            using PFN_MFCreateSample = HRESULT(STDAPICALLTYPE*)(IMFSample**);
            using PFN_MFCreateSinkWriterFromURL = HRESULT(STDAPICALLTYPE*)(LPCWSTR, IMFByteStream*, IMFAttributes*, IMFSinkWriter**);

            const auto fnStartup = reinterpret_cast<PFN_MFStartup>(GetProcAddress(hMfPlat, "MFStartup"));
            const auto fnShutdown = reinterpret_cast<PFN_MFShutdown>(GetProcAddress(hMfPlat, "MFShutdown"));
            const auto fnCreateMediaType = reinterpret_cast<PFN_MFCreateMediaType>(GetProcAddress(hMfPlat, "MFCreateMediaType"));
            const auto fnCreateMemBuf = reinterpret_cast<PFN_MFCreateMemoryBuffer>(GetProcAddress(hMfPlat, "MFCreateMemoryBuffer"));
            const auto fnCreateSample = reinterpret_cast<PFN_MFCreateSample>(GetProcAddress(hMfPlat, "MFCreateSample"));
            const auto fnCreateSinkWriter = reinterpret_cast<PFN_MFCreateSinkWriterFromURL>(GetProcAddress(hMfRw, "MFCreateSinkWriterFromURL"));

            if (!fnStartup || !fnShutdown || !fnCreateMediaType || !fnCreateMemBuf || !fnCreateSample || !fnCreateSinkWriter)
            {
                FreeLibrary(hMfRw);
                FreeLibrary(hMfPlat);
                if (outError) *outError = QStringLiteral("无法解析系统 Media Foundation H.264 编码入口，请改选 AVI 或 GIF 格式。");
                return false;
            }

            const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            const bool needCoUninit = (hrCom == S_OK || hrCom == S_FALSE);

            HRESULT hr = fnStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
            if (FAILED(hr))
                hr = fnStartup(0x00020070, MFSTARTUP_NOSOCKET); // Win7 SP1 MF_VERSION fallback
            if (FAILED(hr))
                hr = fnStartup(0x00010070, MFSTARTUP_NOSOCKET);
            if (FAILED(hr))
            {
                if (needCoUninit) CoUninitialize();
                FreeLibrary(hMfRw);
                FreeLibrary(hMfPlat);
                if (outError) *outError = QStringLiteral("初始化系统视频编码服务失败 (HRESULT=0x%1)。").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
                return false;
            }

            QDir().mkpath(QFileInfo(filePath).absolutePath());
            const QString nativePath = QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath());
            QFile::remove(nativePath);

            const int safeFps = std::clamp(fps, 1, 60);
            int encW = std::max(64, frames.first().width() & ~1);
            int encH = std::max(64, frames.first().height() & ~1);

            auto tryInitWriter = [&](int w, int h, IMFSinkWriter** outWriter, DWORD* outStreamIdx) -> HRESULT {
                *outWriter = nullptr;
                *outStreamIdx = 0;
                IMFSinkWriter* writer = nullptr;
                HRESULT hRes = fnCreateSinkWriter(reinterpret_cast<LPCWSTR>(nativePath.utf16()), nullptr, nullptr, &writer);
                if (FAILED(hRes) || !writer)
                    return FAILED(hRes) ? hRes : E_FAIL;

                IMFMediaType* typeOut = nullptr;
                IMFMediaType* typeIn = nullptr;
                hRes = fnCreateMediaType(&typeOut);
                if (SUCCEEDED(hRes)) hRes = typeOut->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
                if (SUCCEEDED(hRes)) hRes = typeOut->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
                const UINT32 bitrate = static_cast<UINT32>(std::clamp<long long>(
                    static_cast<long long>(w) * static_cast<long long>(h) * safeFps / 3, 6000000LL, 36000000LL));
                if (SUCCEEDED(hRes)) hRes = typeOut->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
                if (SUCCEEDED(hRes)) hRes = typeOut->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
                if (SUCCEEDED(hRes)) hRes = MFSetAttributeSize(typeOut, MF_MT_FRAME_SIZE, static_cast<UINT32>(w), static_cast<UINT32>(h));
                if (SUCCEEDED(hRes)) hRes = MFSetAttributeRatio(typeOut, MF_MT_FRAME_RATE, static_cast<UINT32>(safeFps), 1u);
                if (SUCCEEDED(hRes)) hRes = MFSetAttributeRatio(typeOut, MF_MT_PIXEL_ASPECT_RATIO, 1u, 1u);

                DWORD streamIdx = 0;
                if (SUCCEEDED(hRes)) hRes = writer->AddStream(typeOut, &streamIdx);

                if (SUCCEEDED(hRes)) hRes = fnCreateMediaType(&typeIn);
                if (SUCCEEDED(hRes)) hRes = typeIn->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
                if (SUCCEEDED(hRes)) hRes = typeIn->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
                if (SUCCEEDED(hRes)) hRes = typeIn->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
                if (SUCCEEDED(hRes)) hRes = MFSetAttributeSize(typeIn, MF_MT_FRAME_SIZE, static_cast<UINT32>(w), static_cast<UINT32>(h));
                if (SUCCEEDED(hRes)) hRes = MFSetAttributeRatio(typeIn, MF_MT_FRAME_RATE, static_cast<UINT32>(safeFps), 1u);
                if (SUCCEEDED(hRes)) hRes = MFSetAttributeRatio(typeIn, MF_MT_PIXEL_ASPECT_RATIO, 1u, 1u);
                if (SUCCEEDED(hRes)) hRes = writer->SetInputMediaType(streamIdx, typeIn, nullptr);
                if (SUCCEEDED(hRes)) hRes = writer->BeginWriting();

                if (typeIn) typeIn->Release();
                if (typeOut) typeOut->Release();

                if (FAILED(hRes))
                {
                    writer->Release();
                    QFile::remove(nativePath);
                    return hRes;
                }
                *outWriter = writer;
                *outStreamIdx = streamIdx;
                return S_OK;
            };

            IMFSinkWriter* sinkWriter = nullptr;
            DWORD streamIndex = 0;
            hr = tryInitWriter(encW, encH, &sinkWriter, &streamIndex);
            // 兼容旧版 Win7 H.264 MFT 的 1920x1088 分辨率上限：若超清分辨率建流失败，自动等比收敛至 1080p 重试
            if (FAILED(hr) && (encW > 1920 || encH > 1080))
            {
                const double s = std::min(1920.0 / encW, 1080.0 / encH);
                encW = std::max(64, static_cast<int>(std::floor(encW * s)) & ~1);
                encH = std::max(64, static_cast<int>(std::floor(encH * s)) & ~1);
                hr = tryInitWriter(encW, encH, &sinkWriter, &streamIndex);
            }

            if (FAILED(hr) || !sinkWriter)
            {
                fnShutdown();
                if (needCoUninit) CoUninitialize();
                FreeLibrary(hMfRw);
                FreeLibrary(hMfPlat);
                if (outError)
                {
                    *outError = QStringLiteral("启动 H.264 MP4 编码器失败 (HRESULT=0x%1)，请尝试改选 AVI 或 GIF 格式。")
                                    .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
                }
                return false;
            }

            const DWORD cbWidth = static_cast<DWORD>(encW * 4);
            const DWORD cbBuffer = cbWidth * static_cast<DWORD>(encH);
            const LONGLONG frameDuration100ns = 10000000LL / safeFps;
            LONGLONG rtStart = 0;
            bool allOk = true;

            for (int fi = 0; fi < frames.size(); ++fi)
            {
                QImage img = frames[fi];
                if (img.size() != QSize(encW, encH))
                    img = img.scaled(encW, encH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                img = img.convertToFormat(QImage::Format_RGB32);

                IMFMediaBuffer* mediaBuf = nullptr;
                hr = fnCreateMemBuf(cbBuffer, &mediaBuf);
                if (FAILED(hr) || !mediaBuf)
                {
                    allOk = false;
                    break;
                }

                BYTE* pData = nullptr;
                hr = mediaBuf->Lock(&pData, nullptr, nullptr);
                if (SUCCEEDED(hr) && pData)
                {
                    // Media Foundation RGB32 默认采用自底向上 (Bottom-Up DIB) 行序
                    for (int y = 0; y < encH; ++y)
                    {
                        const uchar* srcLine = img.constScanLine(encH - 1 - y);
                        std::memcpy(pData + static_cast<std::size_t>(y) * cbWidth, srcLine, cbWidth);
                    }
                    mediaBuf->Unlock();
                    mediaBuf->SetCurrentLength(cbBuffer);
                }
                else
                {
                    mediaBuf->Release();
                    allOk = false;
                    break;
                }

                IMFSample* sample = nullptr;
                hr = fnCreateSample(&sample);
                if (SUCCEEDED(hr) && sample)
                {
                    sample->AddBuffer(mediaBuf);
                    sample->SetSampleTime(rtStart);
                    sample->SetSampleDuration(frameDuration100ns);
                    hr = sinkWriter->WriteSample(streamIndex, sample);
                    sample->Release();
                }
                mediaBuf->Release();

                if (FAILED(hr))
                {
                    allOk = false;
                    break;
                }
                rtStart += frameDuration100ns;
            }

            if (allOk)
                hr = sinkWriter->Finalize();
            if (FAILED(hr))
                allOk = false;

            sinkWriter->Release();
            fnShutdown();
            if (needCoUninit) CoUninitialize();
            FreeLibrary(hMfRw);
            FreeLibrary(hMfPlat);

            if (!allOk)
            {
                if (outError) *outError = QStringLiteral("编码写出 MP4 视频流失败。");
                return false;
            }
            return true;
        }
#endif

        QString niceAxisStepFormat(double v, double span)
        {
            if (!std::isfinite(v))
                return QStringLiteral("0");
            if (std::abs(v) <= 1e-13 * std::max(1.0, span))
                v = 0.0;
            const double av = std::abs(v);
            if (av != 0.0 && (av >= 1e5 || av < 1e-3))
                return QString::number(v, 'e', 2);
            if (span < 0.05)
                return QString::number(v, 'f', 4);
            if (span < 0.5)
                return QString::number(v, 'f', 3);
            if (span < 10.0)
                return QString::number(v, 'f', 2);
            if (span < 200.0)
                return QString::number(v, 'f', 1);
            return QString::number(v, 'f', 0);
        }

        double computeNiceTickStep(double span, int targetTicks)
        {
            if (!std::isfinite(span) || span <= 0.0)
                return 1.0;
            const double raw = span / std::max(2, targetTicks);
            const double mag = std::pow(10.0, std::floor(std::log10(raw)));
            const double norm = raw / mag;
            double mult = 1.0;
            if (norm >= 7.5) mult = 10.0;
            else if (norm >= 3.5) mult = 5.0;
            else if (norm >= 2.2) mult = 2.5;
            else if (norm >= 1.5) mult = 2.0;
            return mult * mag;
        }
    } // namespace

    void MotionMediaExporter::stampOverlayBadge(QImage& image, const QString& badgeText)
    {
        const QString text = badgeText.trimmed();
        if (image.isNull() || text.isEmpty())
            return;

        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const double scale = std::clamp(image.height() / 900.0, 0.85, 2.5);
        QFont font = QApplication::font();
        font.setPixelSize(std::max(13, static_cast<int>(std::lround(15.0 * scale))));
        font.setWeight(QFont::DemiBold);
        p.setFont(font);

        const QFontMetricsF fm(font);
        const qreal padX = 12.0 * scale;
        const qreal padY = 6.0 * scale;
        const qreal margin = 14.0 * scale;
        const QStringList lines = text.split(QLatin1Char('\n'), QString::SkipEmptyParts);
        qreal maxLineW = 0.0;
        for (const QString& ln : lines)
            maxLineW = std::max(maxLineW, fm.horizontalAdvance(ln));

        const qreal boxW = std::min<qreal>(image.width() - 2 * margin, maxLineW + 2 * padX);
        const qreal lineH = fm.height() * 1.15;
        const qreal boxH = lines.size() * lineH + 2 * padY;
        const QRectF box(margin, image.height() - margin - boxH, boxW, boxH);

        p.setPen(QPen(QColor(255, 255, 255, 190), 1.0 * scale));
        p.setBrush(QColor(18, 28, 45, 182));
        p.drawRoundedRect(box, 5.0 * scale, 5.0 * scale);

        p.setPen(QColor(246, 250, 255));
        for (int i = 0; i < lines.size(); ++i)
        {
            const QRectF lr(box.left() + padX, box.top() + padY + i * lineH, boxW - 2 * padX, lineH);
            p.drawText(lr, Qt::AlignLeft | Qt::AlignVCenter,
                       fm.elidedText(lines[i], Qt::ElideRight, lr.width()));
        }
    }

    QImage MotionMediaExporter::captureActiveViewportImage(
        double scaleFactor,
        int explicitWidth,
        int explicitHeight,
        const QString& overlayStampText)
    {
        auto* vm = MechPreData::mViewportModelManager::getInstance()
                       ? MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()
                       : nullptr;
        auto* pre = vm ? vm->getPreRenderWidget() : nullptr;
        if (!pre)
            return QImage();

        pre->updatePaint();
        auto* glw = qobject_cast<QOpenGLWidget*>(pre->getOsgWidget());
        if (glw)
            glw->update();
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);

        // 将 grabFramebuffer() 读回的 FBO 缓冲按原始 RGB 字节直接转为不透明 Format_RGB32（严禁调 convertToFormat 做反预乘）：
        // OSG（Logo2DRender、坐标轴文字等）以非预乘 glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA) 写入 FBO，
        // 使得 FBO 中 RGB 本身已是最终上屏颜色，而 Alpha 被拉低至 ~214（RGB > A）。
        // Qt 将 grabFramebuffer() 标为 Premultiplied 后，convertToFormat(RGB32) 会除以 Alpha 导致 Logo 截断发白偏黄，
        // QWidget::grab() 则会触发无截断反预乘整数溢出使柔金 Logo 变蓝、左下角坐标系字母变紫。
        // 直接保留原始 R/G/B 并将 Alpha 置 0xFF，与屏幕实时合成逐像素完全一致。
        const auto stripAlphaWithoutUnpremultiply = [](const QImage& raw) -> QImage {
            if (raw.isNull())
                return QImage();
            const int w = raw.width();
            const int h = raw.height();
            const QImage::Format fmt = raw.format();
            if (fmt == QImage::Format_ARGB32_Premultiplied
                || fmt == QImage::Format_ARGB32
                || fmt == QImage::Format_RGB32)
            {
                QImage out(w, h, QImage::Format_RGB32);
                for (int y = 0; y < h; ++y)
                {
                    const auto* src = reinterpret_cast<const quint32*>(raw.constScanLine(y));
                    auto* dst = reinterpret_cast<quint32*>(out.scanLine(y));
                    for (int x = 0; x < w; ++x)
                        dst[x] = 0xFF000000u | (src[x] & 0x00FFFFFFu);
                }
                return out;
            }
            if (fmt == QImage::Format_RGBA8888_Premultiplied
                || fmt == QImage::Format_RGBA8888
                || fmt == QImage::Format_RGBX8888)
            {
                QImage out(w, h, QImage::Format_RGB32);
                for (int y = 0; y < h; ++y)
                {
                    const uchar* src = raw.constScanLine(y);
                    auto* dst = reinterpret_cast<quint32*>(out.scanLine(y));
                    for (int x = 0; x < w; ++x)
                        dst[x] = qRgb(src[x * 4 + 0], src[x * 4 + 1], src[x * 4 + 2]);
                }
                return out;
            }
            return raw.convertToFormat(QImage::Format_RGB32);
        };

        QImage canvas;
        if (glw && glw->width() > 8 && glw->height() > 8)
        {
            canvas = stripAlphaWithoutUnpremultiply(glw->grabFramebuffer());
            const qreal dpr = std::max<qreal>(1.0, glw->devicePixelRatioF());

            // 叠加可能存在的独立 Qt 浮层子控件（跳过 OpenGL 画布本身）
            const auto children = pre->findChildren<QWidget*>();
            QPainter overlayPainter(&canvas);
            for (QWidget* child : children)
            {
                if (!child || child == glw || child->isAncestorOf(glw) || glw->isAncestorOf(child))
                    continue;
                if (!child->isVisible() || child->parentWidget() != pre || child->width() <= 2 || child->height() <= 2)
                    continue;
                const QPixmap childPix = child->grab();
                if (!childPix.isNull())
                {
                    const QPoint rel = child->mapTo(glw, QPoint(0, 0));
                    overlayPainter.drawPixmap(QRect(qRound(rel.x() * dpr),
                                                    qRound(rel.y() * dpr),
                                                    qRound(child->width() * dpr),
                                                    qRound(child->height() * dpr)),
                                              childPix);
                }
            }
        }
        else
        {
            canvas = stripAlphaWithoutUnpremultiply(pre->grab().toImage());
        }

        if (canvas.isNull())
            return QImage();

        int outW = canvas.width();
        int outH = canvas.height();
        if (explicitWidth > 16 && explicitHeight > 16)
        {
            outW = explicitWidth;
            outH = explicitHeight;
        }
        else if (std::abs(scaleFactor - 1.0) > 1e-3 && scaleFactor > 0.1)
        {
            outW = std::clamp(static_cast<int>(std::lround(canvas.width() * scaleFactor)), 64, 7680);
            outH = std::clamp(static_cast<int>(std::lround(canvas.height() * scaleFactor)), 64, 4320);
        }

        if (outW != canvas.width() || outH != canvas.height())
        {
            // 若目标宽高比与视口不同，采用原边缘背景色无变形居中填充，绝不拉伸扭曲三维机构几何比例
            const QImage scaled = canvas.scaled(outW, outH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            if (scaled.size() == QSize(outW, outH))
            {
                canvas = scaled;
            }
            else
            {
                const QColor padBg = canvas.pixelColor(2, 2);
                QImage padded(outW, outH, QImage::Format_RGB32);
                padded.fill(padBg);
                QPainter pp(&padded);
                pp.drawImage((outW - scaled.width()) / 2, (outH - scaled.height()) / 2, scaled);
                pp.end();
                canvas = std::move(padded);
            }
        }

        if (!overlayStampText.trimmed().isEmpty())
            stampOverlayBadge(canvas, overlayStampText);

        return canvas;
    }

    bool MotionMediaExporter::exportViewportImageToFile(
        const QString& filePath,
        double scaleFactor,
        const QString& overlayStampText,
        QString* outError,
        QSize* outPixelSize)
    {
        if (filePath.trimmed().isEmpty())
        {
            if (outError) *outError = QStringLiteral("未指定图像输出路径。");
            return false;
        }

        const QImage img = captureActiveViewportImage(scaleFactor, 0, 0, overlayStampText);
        if (img.isNull())
        {
            if (outError) *outError = QStringLiteral("当前没有活动的运动三维视口可供导出。");
            return false;
        }

        if (outPixelSize)
            *outPixelSize = img.size();

        QDir().mkpath(QFileInfo(filePath).absolutePath());
        const QString ext = QFileInfo(filePath).suffix().trimmed().toLower();
        if (ext == QLatin1String("pdf"))
        {
            QPdfWriter pdf(filePath);
            pdf.setPageSize(QPageSize(QPageSize::A4));
            pdf.setPageOrientation(QPageLayout::Landscape);
            pdf.setResolution(300);
            QPainter painter(&pdf);
            if (!painter.isActive())
            {
                if (outError) *outError = QStringLiteral("无法写入 PDF 图像文件：%1").arg(filePath);
                return false;
            }
            const QRect pageRect = painter.viewport();
            const QImage fitted = img.scaled(pageRect.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
            painter.drawImage((pageRect.width() - fitted.width()) / 2,
                              (pageRect.height() - fitted.height()) / 2,
                              fitted);
            painter.end();
            return true;
        }

        QImageWriter writer(filePath);
        if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg"))
            writer.setQuality(96);
        if (!writer.write(img))
        {
            if (outError) *outError = QStringLiteral("保存图片失败：%1").arg(writer.errorString());
            return false;
        }
        return true;
    }

    bool MotionMediaExporter::exportViewportImageInteractive(
        QWidget* parent,
        const QString& defaultBaseName,
        const QString& defaultOverlayText)
    {
        QWidget* hostParent = motionDialogParent(parent);
        QDialog dlg(hostParent);
        dlg.setWindowTitle(QStringLiteral("导出三维视口高清图片"));
        dlg.setModal(true);
        dlg.setMinimumWidth(420);

        auto* rootLay = new QVBoxLayout(&dlg);
        rootLay->setContentsMargins(14, 12, 14, 12);
        rootLay->setSpacing(10);

        auto* form = new QFormLayout();
        form->setSpacing(8);

        auto* cmbScale = new QComboBox(&dlg);
        cmbScale->addItem(QStringLiteral("1× 原生视口分辨率"), 1.0);
        cmbScale->addItem(QStringLiteral("2× 高清双倍采样（推荐报告插图）"), 2.0);
        cmbScale->addItem(QStringLiteral("4× 超清印刷级采样"), 4.0);
        cmbScale->setCurrentIndex(1);
        form->addRow(QStringLiteral("输出清晰度:"), cmbScale);

        auto* cmbFmt = new QComboBox(&dlg);
        cmbFmt->addItem(QStringLiteral("PNG 无损高清图像 (*.png)"), QStringLiteral("png"));
        cmbFmt->addItem(QStringLiteral("JPEG 高质量图像 (*.jpg)"), QStringLiteral("jpg"));
        cmbFmt->addItem(QStringLiteral("BMP 无压缩位图 (*.bmp)"), QStringLiteral("bmp"));
        cmbFmt->addItem(QStringLiteral("PDF 矢量页面归档 (*.pdf)"), QStringLiteral("pdf"));
        form->addRow(QStringLiteral("文件格式:"), cmbFmt);

        auto* chkStamp = new QCheckBox(QStringLiteral("叠加仿真工况与时刻标签"), &dlg);
        chkStamp->setChecked(!defaultOverlayText.trimmed().isEmpty());
        auto* edtStamp = new QLineEdit(defaultOverlayText, &dlg);
        edtStamp->setPlaceholderText(QStringLiteral("例如：微特电机精密传动 | t = 0.300 s | Von Mises 应力云图"));
        edtStamp->setEnabled(chkStamp->isChecked());
        QObject::connect(chkStamp, &QCheckBox::toggled, edtStamp, &QWidget::setEnabled);
        form->addRow(chkStamp);
        form->addRow(QStringLiteral("标签内容:"), edtStamp);

        rootLay->addLayout(form);

        auto* btnRow = new QHBoxLayout();
        btnRow->addStretch();
        auto* btnOk = new QPushButton(QStringLiteral("选择路径并导出…"), &dlg);
        auto* btnCancel = new QPushButton(QStringLiteral("取消"), &dlg);
        styleMotionPrimaryButton(btnOk, true);
        styleMotionSecondaryButton(btnCancel, true);
        btnRow->addWidget(btnOk);
        btnRow->addWidget(btnCancel);
        rootLay->addLayout(btnRow);

        QObject::connect(btnOk, &QPushButton::clicked, &dlg, &QDialog::accept);
        QObject::connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);

        if (dlg.exec() != QDialog::Accepted)
            return false;

        const QString ext = cmbFmt->currentData().toString();
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
        const QString suggested = QStringLiteral("%1_%2.%3")
                                      .arg(defaultBaseName.trimmed().isEmpty() ? QStringLiteral("motion_viewport") : defaultBaseName.trimmed(),
                                           stamp,
                                           ext);
        const QString filter = QStringLiteral("PNG 图像 (*.png);;JPEG 图像 (*.jpg *.jpeg);;BMP 位图 (*.bmp);;PDF 文档 (*.pdf)");
        QString selectedFilter;
        if (ext == QLatin1String("jpg")) selectedFilter = QStringLiteral("JPEG 图像 (*.jpg *.jpeg)");
        else if (ext == QLatin1String("bmp")) selectedFilter = QStringLiteral("BMP 位图 (*.bmp)");
        else if (ext == QLatin1String("pdf")) selectedFilter = QStringLiteral("PDF 文档 (*.pdf)");
        else selectedFilter = QStringLiteral("PNG 图像 (*.png)");

        const QString savePath = QFileDialog::getSaveFileName(
            hostParent, QStringLiteral("保存三维视口高清图片"), suggested, filter, &selectedFilter);
        if (savePath.isEmpty())
            return false;

        QString err;
        QSize pxSize;
        const QString badge = chkStamp->isChecked() ? edtStamp->text().trimmed() : QString();
        if (!exportViewportImageToFile(savePath, cmbScale->currentData().toDouble(), badge, &err, &pxSize))
        {
            if (!isSilentUiMode())
                MechMainWindow::mFramelessMessageBox::warning(hostParent, QStringLiteral("导出图片失败"), err);
            notifyOutputMessage(err, true);
            return false;
        }

        notifyOutputMessage(QStringLiteral("已导出高清视图图片：%1（%2×%3 px）")
                                .arg(savePath)
                                .arg(pxSize.width())
                                .arg(pxSize.height()),
                            false);
        return true;
    }

    bool MotionMediaExporter::writeFramesToVideoFile(
        const QString& filePath,
        const QVector<QImage>& frames,
        int fps,
        QString* outError)
    {
        if (frames.isEmpty())
        {
            if (outError) *outError = QStringLiteral("没有可导出的动画帧。");
            return false;
        }

        const QFileInfo fi(filePath);
        const QString ext = fi.suffix().trimmed().toLower();
        if (ext == QLatin1String("gif"))
            return writeAnimatedGifFile(filePath, frames, fps, outError);
        if (ext == QLatin1String("avi"))
            return writeUncompressedAviFile(filePath, frames, fps, outError);
        if (ext == QLatin1String("png") || ext == QLatin1String("jpg") || ext == QLatin1String("jpeg"))
        {
            const QString dirPath = fi.absolutePath();
            QDir().mkpath(dirPath);
            const QString base = fi.completeBaseName().isEmpty() ? QStringLiteral("frame") : fi.completeBaseName();
            const QString imgExt = ext.isEmpty() ? QStringLiteral("png") : ext;
            for (int i = 0; i < frames.size(); ++i)
            {
                const QString seqFile = QDir(dirPath).filePath(
                    QStringLiteral("%1_%2.%3").arg(base).arg(i, 4, 10, QLatin1Char('0')).arg(imgExt));
                if (!frames[i].save(seqFile))
                {
                    if (outError) *outError = QStringLiteral("写入序列帧失败：%1").arg(seqFile);
                    return false;
                }
            }
            return true;
        }

#ifdef _WIN32
        return writeMp4ViaDynamicMediaFoundation(filePath, frames, fps, outError);
#else
        return writeAnimatedGifFile(filePath, frames, fps, outError);
#endif
    }

    bool MotionMediaExporter::exportAnimationSequence(
        const AnimationExportOptions& opts,
        const std::function<QImage(double, int, int)>& frameGrabber,
        QString* outError,
        const std::function<bool(int, int)>& progressCallback)
    {
        if (opts.filePath.trimmed().isEmpty())
        {
            if (outError) *outError = QStringLiteral("未指定动画输出文件路径。");
            return false;
        }
        if (!frameGrabber)
        {
            if (outError) *outError = QStringLiteral("内部错误：未提供动画帧渲染回调。");
            return false;
        }

        const int totalOut = std::clamp(opts.totalOutputFrames, 2, 3600);
        const double t0 = opts.startTimeSec;
        const double t1 = std::max(t0, opts.endTimeSec);

        QVector<QImage> captured;
        captured.reserve(totalOut);

        for (int i = 0; i < totalOut; ++i)
        {
            if (progressCallback && !progressCallback(i, totalOut))
            {
                if (outError) *outError = QStringLiteral("已取消动画导出。");
                return false;
            }

            const double alpha = (totalOut > 1) ? (static_cast<double>(i) / static_cast<double>(totalOut - 1)) : 0.0;
            const double simT = t0 + alpha * (t1 - t0);
            QImage frame = frameGrabber(simT, i, totalOut);
            if (frame.isNull())
            {
                if (outError) *outError = QStringLiteral("抓取第 %1 / %2 帧三维画面失败。").arg(i + 1).arg(totalOut);
                return false;
            }

            if (opts.overlayTimeStamp)
            {
                const QString prefix = opts.overlayPrefix.trimmed();
                const QString stamp = prefix.isEmpty()
                    ? QStringLiteral("t = %1 s  (%2 / %3)").arg(simT, 0, 'f', 3).arg(i + 1).arg(totalOut)
                    : QStringLiteral("%1  |  t = %2 s  (%3 / %4)").arg(prefix).arg(simT, 0, 'f', 3).arg(i + 1).arg(totalOut);
                stampOverlayBadge(frame, stamp);
            }
            captured.push_back(std::move(frame));
        }

        if (progressCallback && !progressCallback(totalOut, totalOut))
        {
            if (outError) *outError = QStringLiteral("已取消动画导出。");
            return false;
        }

        return writeFramesToVideoFile(opts.filePath, captured, opts.fps, outError);
    }

    void MotionMediaExporter::renderPublicationSeriesChart(
        QPainter& painter,
        const QRectF& bounds,
        const PublicationCurveSeries& series)
    {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);

        painter.fillRect(bounds, Qt::white);
        if (!series.isValid() || bounds.width() < 120.0 || bounds.height() < 90.0)
        {
            painter.restore();
            return;
        }

        double xMin = std::numeric_limits<double>::infinity();
        double xMax = -std::numeric_limits<double>::infinity();
        double yMin = std::numeric_limits<double>::infinity();
        double yMax = -std::numeric_limits<double>::infinity();

        for (int c = 0; c < series.xs.size(); ++c)
        {
            const auto& xv = series.xs[c];
            const auto& yv = series.ys[c];
            const int n = std::min(xv.size(), yv.size());
            for (int k = 0; k < n; ++k)
            {
                if (!std::isfinite(xv[k]) || !std::isfinite(yv[k]))
                    continue;
                xMin = std::min(xMin, xv[k]);
                xMax = std::max(xMax, xv[k]);
                yMin = std::min(yMin, yv[k]);
                yMax = std::max(yMax, yv[k]);
            }
        }

        if (!std::isfinite(xMin) || !std::isfinite(yMin))
        {
            painter.restore();
            return;
        }
        if (xMax - xMin <= 1e-12)
        {
            const double pad = std::max(0.5, std::abs(xMin) * 0.05);
            xMin -= pad;
            xMax += pad;
        }
        if (yMax - yMin <= 1e-12)
        {
            const double pad = std::max(0.5, std::abs(yMin) * 0.08 + 1e-3);
            yMin -= pad;
            yMax += pad;
        }
        else
        {
            const double yPad = 0.06 * (yMax - yMin);
            yMin -= yPad;
            yMax += yPad;
        }

        const double s = std::clamp(bounds.height() / 720.0, 0.75, 2.5);
        QFont titleFont = QApplication::font();
        titleFont.setPixelSize(std::max(14, static_cast<int>(std::lround(19.0 * s))));
        titleFont.setWeight(QFont::Bold);

        QFont axisTitleFont = QApplication::font();
        axisTitleFont.setPixelSize(std::max(12, static_cast<int>(std::lround(14.0 * s))));
        axisTitleFont.setWeight(QFont::DemiBold);

        QFont tickFont = QApplication::font();
        tickFont.setPixelSize(std::max(10, static_cast<int>(std::lround(12.0 * s))));

        const bool hasTitle = !series.chartTitle.trimmed().isEmpty();
        const bool hasSub = !series.subtitle.trimmed().isEmpty();
        const qreal topMargin = bounds.top() + (hasTitle ? (hasSub ? 64.0 * s : 46.0 * s) : 24.0 * s);
        const qreal bottomMargin = bounds.bottom() - 56.0 * s;
        const qreal leftMargin = bounds.left() + 86.0 * s;
        const qreal rightMargin = bounds.right() - 28.0 * s;
        const QRectF plotRect(leftMargin, topMargin,
                              std::max<qreal>(40.0, rightMargin - leftMargin),
                              std::max<qreal>(40.0, bottomMargin - topMargin));

        // 标题与副标题
        if (hasTitle)
        {
            painter.setFont(titleFont);
            painter.setPen(QColor(22, 31, 46));
            painter.drawText(QRectF(bounds.left() + 20 * s, bounds.top() + 10 * s, bounds.width() - 40 * s, 26 * s),
                             Qt::AlignHCenter | Qt::AlignVCenter,
                             series.chartTitle.trimmed());
        }
        if (hasSub)
        {
            painter.setFont(tickFont);
            painter.setPen(QColor(95, 109, 126));
            painter.drawText(QRectF(bounds.left() + 20 * s, bounds.top() + 36 * s, bounds.width() - 40 * s, 20 * s),
                             Qt::AlignHCenter | Qt::AlignVCenter,
                             series.subtitle.trimmed());
        }

        // 绘图区底框与网格线
        painter.fillRect(plotRect, QColor(251, 252, 254));

        const double xSpan = xMax - xMin;
        const double ySpan = yMax - yMin;
        const double xStep = computeNiceTickStep(xSpan, 8);
        const double yStep = computeNiceTickStep(ySpan, 6);

        auto mapX = [&](double x) -> qreal {
            return plotRect.left() + ((x - xMin) / xSpan) * plotRect.width();
        };
        auto mapY = [&](double y) -> qreal {
            return plotRect.bottom() - ((y - yMin) / ySpan) * plotRect.height();
        };

        painter.setFont(tickFont);
        const QFontMetricsF tickFm(tickFont);
        const QPen gridPen(QColor(224, 230, 238), 1.0 * s, Qt::DashLine);
        const QPen zeroPen(QColor(180, 190, 204), 1.2 * s, Qt::SolidLine);
        const QPen tickMarkPen(QColor(72, 84, 102), 1.1 * s);

        // X 轴网格与刻度
        const double xFirst = std::ceil(xMin / xStep) * xStep;
        for (double xv = xFirst; xv <= xMax + 1e-9 * xStep; xv += xStep)
        {
            const qreal px = mapX(xv);
            if (px < plotRect.left() - 0.5 || px > plotRect.right() + 0.5)
                continue;
            painter.setPen(std::abs(xv) <= 1e-12 * xSpan ? zeroPen : gridPen);
            painter.drawLine(QPointF(px, plotRect.top()), QPointF(px, plotRect.bottom()));
            painter.setPen(tickMarkPen);
            painter.drawLine(QPointF(px, plotRect.bottom()), QPointF(px, plotRect.bottom() + 4.0 * s));
            const QString lbl = niceAxisStepFormat(xv, xSpan);
            painter.setPen(QColor(52, 64, 84));
            painter.drawText(QRectF(px - 42.0 * s, plotRect.bottom() + 6.0 * s, 84.0 * s, tickFm.height() + 2.0),
                             Qt::AlignHCenter | Qt::AlignTop, lbl);
        }

        // Y 轴网格与刻度
        const double yFirst = std::ceil(yMin / yStep) * yStep;
        for (double yv = yFirst; yv <= yMax + 1e-9 * yStep; yv += yStep)
        {
            const qreal py = mapY(yv);
            if (py < plotRect.top() - 0.5 || py > plotRect.bottom() + 0.5)
                continue;
            painter.setPen(std::abs(yv) <= 1e-12 * ySpan ? zeroPen : gridPen);
            painter.drawLine(QPointF(plotRect.left(), py), QPointF(plotRect.right(), py));
            painter.setPen(tickMarkPen);
            painter.drawLine(QPointF(plotRect.left() - 4.0 * s, py), QPointF(plotRect.left(), py));
            const QString lbl = niceAxisStepFormat(yv, ySpan);
            painter.setPen(QColor(52, 64, 84));
            painter.drawText(QRectF(bounds.left() + 4.0 * s, py - tickFm.height() * 0.55,
                                    plotRect.left() - bounds.left() - 10.0 * s, tickFm.height() + 2.0),
                             Qt::AlignRight | Qt::AlignVCenter, lbl);
        }

        // 坐标轴外框与轴标题
        painter.setPen(QPen(QColor(60, 72, 90), 1.3 * s));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(plotRect);

        painter.setFont(axisTitleFont);
        painter.setPen(QColor(26, 36, 52));
        painter.drawText(QRectF(plotRect.left(), bounds.bottom() - 26.0 * s, plotRect.width(), 22.0 * s),
                         Qt::AlignHCenter | Qt::AlignVCenter,
                         series.xAxisTitle.isEmpty() ? QStringLiteral("时间 (s)") : series.xAxisTitle);

        painter.save();
        painter.translate(bounds.left() + 18.0 * s, plotRect.center().y());
        painter.rotate(-90.0);
        painter.drawText(QRectF(-plotRect.height() * 0.5, -12.0 * s, plotRect.height(), 24.0 * s),
                         Qt::AlignHCenter | Qt::AlignVCenter,
                         series.yAxisTitle.isEmpty() ? QStringLiteral("数值") : series.yAxisTitle);
        painter.restore();

        // 绘制多条矢量折线与极值点标记
        static const QColor kFallbackPalette[8] = {
            QColor(25, 113, 194), QColor(224, 49, 49),  QColor(47, 158, 68),  QColor(240, 140, 0),
            QColor(112, 72, 232), QColor(12, 133, 153), QColor(194, 37, 92),  QColor(92, 148, 13)
        };

        painter.save();
        painter.setClipRect(plotRect.adjusted(0.5, 0.5, -0.5, -0.5));
        for (int c = 0; c < series.xs.size(); ++c)
        {
            const auto& xv = series.xs[c];
            const auto& yv = series.ys[c];
            const int n = std::min(xv.size(), yv.size());
            if (n <= 0)
                continue;

            const QColor col = (c < series.colors.size() && series.colors[c].isValid())
                ? series.colors[c]
                : kFallbackPalette[c % 8];

            QPainterPath path;
            bool inSeg = false;
            int peakIdx = -1;
            double peakAbs = -1.0;

            for (int k = 0; k < n; ++k)
            {
                if (!std::isfinite(xv[k]) || !std::isfinite(yv[k]))
                {
                    inSeg = false;
                    continue;
                }
                const QPointF pt(mapX(xv[k]), mapY(yv[k]));
                if (!inSeg)
                {
                    path.moveTo(pt);
                    inSeg = true;
                }
                else
                {
                    path.lineTo(pt);
                }
                if (std::abs(yv[k]) > peakAbs)
                {
                    peakAbs = std::abs(yv[k]);
                    peakIdx = k;
                }
            }

            painter.setPen(QPen(col, 2.1 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);

            if (series.showPeakAnnotations && peakIdx >= 0 && series.xs.size() <= 4 && n >= 3)
            {
                const QPointF pkPt(mapX(xv[peakIdx]), mapY(yv[peakIdx]));
                painter.setPen(QPen(Qt::white, 1.4 * s));
                painter.setBrush(col);
                painter.drawEllipse(pkPt, 3.8 * s, 3.8 * s);
            }
        }
        painter.restore();

        // 右上角白底半透明图例卡片
        if (!series.titles.isEmpty())
        {
            painter.setFont(tickFont);
            qreal maxTextW = 0.0;
            const int nLeg = std::min<int>(series.titles.size(), 10);
            for (int i = 0; i < nLeg; ++i)
                maxTextW = std::max(maxTextW, tickFm.horizontalAdvance(series.titles[i]));

            const qreal swatchW = 22.0 * s;
            const qreal pad = 8.0 * s;
            const qreal rowH = tickFm.height() + 4.0 * s;
            const qreal legW = std::min<qreal>(plotRect.width() * 0.52, swatchW + maxTextW + 3 * pad);
            const qreal legH = nLeg * rowH + 2 * pad;
            const QRectF legBox(plotRect.right() - legW - 10.0 * s, plotRect.top() + 10.0 * s, legW, legH);

            painter.setPen(QPen(QColor(203, 213, 225), 1.0 * s));
            painter.setBrush(QColor(255, 255, 255, 236));
            painter.drawRoundedRect(legBox, 4.0 * s, 4.0 * s);

            for (int i = 0; i < nLeg; ++i)
            {
                const QColor col = (i < series.colors.size() && series.colors[i].isValid())
                    ? series.colors[i]
                    : kFallbackPalette[i % 8];
                const qreal ry = legBox.top() + pad + i * rowH;
                const qreal cy = ry + rowH * 0.5;
                painter.setPen(QPen(col, 2.4 * s));
                painter.drawLine(QPointF(legBox.left() + pad, cy), QPointF(legBox.left() + pad + swatchW, cy));

                painter.setPen(QColor(30, 41, 59));
                const QRectF tr(legBox.left() + 2 * pad + swatchW, ry,
                                legBox.width() - 3 * pad - swatchW, rowH);
                painter.drawText(tr, Qt::AlignLeft | Qt::AlignVCenter,
                                 tickFm.elidedText(series.titles[i], Qt::ElideRight, tr.width()));
            }
        }

        painter.restore();
    }

    bool MotionMediaExporter::exportPublicationSeriesToFile(
        const QString& filePath,
        const PublicationCurveSeries& series,
        QSize pixelSize,
        QString* outError)
    {
        if (filePath.trimmed().isEmpty())
        {
            if (outError) *outError = QStringLiteral("未指定曲线图输出文件路径。");
            return false;
        }
        if (!series.isValid())
        {
            if (outError) *outError = QStringLiteral("当前没有可导出的可见曲线数据，请先添加并勾选至少一条结果曲线。");
            return false;
        }

        const int outW = std::clamp(pixelSize.width(), 320, 7680);
        const int outH = std::clamp(pixelSize.height(), 240, 4320);
        QDir().mkpath(QFileInfo(filePath).absolutePath());
        const QString ext = QFileInfo(filePath).suffix().trimmed().toLower();

        if (ext == QLatin1String("svg"))
        {
            QSvgGenerator svg;
            svg.setFileName(filePath);
            svg.setSize(QSize(outW, outH));
            svg.setViewBox(QRect(0, 0, outW, outH));
            svg.setTitle(series.chartTitle.isEmpty() ? QStringLiteral("MxSim.Motion 结果曲线") : series.chartTitle);
            QPainter painter(&svg);
            if (!painter.isActive())
            {
                if (outError) *outError = QStringLiteral("无法创建 SVG 矢量曲线文件：%1").arg(filePath);
                return false;
            }
            renderPublicationSeriesChart(painter, QRectF(0, 0, outW, outH), series);
            painter.end();
            return true;
        }

        if (ext == QLatin1String("pdf"))
        {
            QPdfWriter pdf(filePath);
            pdf.setPageSize(QPageSize(QPageSize::A4));
            pdf.setPageOrientation(QPageLayout::Landscape);
            pdf.setResolution(300);
            QPainter painter(&pdf);
            if (!painter.isActive())
            {
                if (outError) *outError = QStringLiteral("无法创建 PDF 矢量曲线文件：%1").arg(filePath);
                return false;
            }
            renderPublicationSeriesChart(painter, QRectF(painter.viewport()), series);
            painter.end();
            return true;
        }

        QImage img(outW, outH, QImage::Format_RGB32);
        img.fill(Qt::white);
        {
            QPainter painter(&img);
            renderPublicationSeriesChart(painter, QRectF(0, 0, outW, outH), series);
        }
        QImageWriter writer(filePath);
        if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg"))
            writer.setQuality(96);
        if (!writer.write(img))
        {
            if (outError) *outError = QStringLiteral("保存曲线图片失败：%1").arg(writer.errorString());
            return false;
        }
        return true;
    }

    bool MotionMediaExporter::exportPublicationSeriesInteractive(
        QWidget* parent,
        const PublicationCurveSeries& series,
        const QString& defaultBaseName)
    {
        QWidget* hostParent = motionDialogParent(parent);
        if (!series.isValid())
        {
            const QString msg = QStringLiteral("当前没有可导出的可见结果曲线，请先在曲线列表添加至少一条可见曲线。");
            if (!isSilentUiMode())
                MechMainWindow::mFramelessMessageBox::information(hostParent, QStringLiteral("导出曲线图"), msg);
            notifyOutputMessage(msg, true);
            return false;
        }

        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
        const QString suggested = QStringLiteral("%1_%2.png")
                                      .arg(defaultBaseName.trimmed().isEmpty() ? QStringLiteral("motion_curve") : defaultBaseName.trimmed(),
                                           stamp);
        const QString filter = QStringLiteral(
            "高清 PNG 曲线图 (*.png);;SVG 无损矢量曲线图 (*.svg);;PDF 矢量报告页 (*.pdf);;JPEG 图像 (*.jpg)");
        const QString savePath = QFileDialog::getSaveFileName(
            hostParent, QStringLiteral("导出结果曲线图（支持 PNG / SVG 矢量 / PDF）"), suggested, filter);
        if (savePath.isEmpty())
            return false;

        QString err;
        if (!exportPublicationSeriesToFile(savePath, series, QSize(1800, 1080), &err))
        {
            if (!isSilentUiMode())
                MechMainWindow::mFramelessMessageBox::warning(hostParent, QStringLiteral("导出曲线图失败"), err);
            notifyOutputMessage(err, true);
            return false;
        }

        notifyOutputMessage(QStringLiteral("已导出高清曲线图：%1").arg(savePath), false);
        return true;
    }

    bool MotionMediaExporter::exportWidgetChartToFile(
        QWidget* chartWidget,
        const QString& filePath,
        const QString& titleBanner,
        double scaleFactor,
        QString* outError)
    {
        if (!chartWidget)
        {
            if (outError) *outError = QStringLiteral("未找到可导出的图表控件。");
            return false;
        }
        if (filePath.trimmed().isEmpty())
        {
            if (outError) *outError = QStringLiteral("未指定图表导出路径。");
            return false;
        }

        // 若图表页尚未首次展示或处于折叠窄栏，临时赋予清晰的标准宽高进行布局绘制，导完立即恢复原尺寸
        const QSize origSize = chartWidget->size();
        const bool needTempResize = (origSize.width() < 480 || origSize.height() < 260);
        const QSize renderLogicalSize = needTempResize
            ? QSize(std::max(960, origSize.width()), std::max(540, origSize.height()))
            : origSize;
        if (needTempResize)
            chartWidget->resize(renderLogicalSize);

        const int bannerH = titleBanner.trimmed().isEmpty() ? 0 : 38;
        const int logicalW = renderLogicalSize.width();
        const int logicalH = renderLogicalSize.height() + bannerH;

        QDir().mkpath(QFileInfo(filePath).absolutePath());
        const QString ext = QFileInfo(filePath).suffix().trimmed().toLower();

        auto paintBannerAndWidget = [&](QPainter& painter, double sx, double sy) {
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setRenderHint(QPainter::TextAntialiasing, true);
            painter.scale(sx, sy);
            painter.fillRect(QRect(0, 0, logicalW, logicalH), Qt::white);
            if (bannerH > 0)
            {
                QFont f = QApplication::font();
                f.setPixelSize(16);
                f.setWeight(QFont::Bold);
                painter.setFont(f);
                painter.setPen(QColor(22, 31, 46));
                painter.drawText(QRect(12, 4, logicalW - 24, bannerH - 6),
                                 Qt::AlignHCenter | Qt::AlignVCenter,
                                 titleBanner.trimmed());
            }
            chartWidget->render(&painter, QPoint(0, bannerH), QRegion(), QWidget::DrawChildren);
        };

        bool ok = true;
        if (ext == QLatin1String("svg"))
        {
            QSvgGenerator svg;
            svg.setFileName(filePath);
            svg.setSize(QSize(logicalW, logicalH));
            svg.setViewBox(QRect(0, 0, logicalW, logicalH));
            svg.setTitle(titleBanner.isEmpty() ? QStringLiteral("MxSim.Motion 分析图表") : titleBanner);
            QPainter painter(&svg);
            if (!painter.isActive())
            {
                ok = false;
                if (outError) *outError = QStringLiteral("无法写入 SVG 矢量图表：%1").arg(filePath);
            }
            else
            {
                paintBannerAndWidget(painter, 1.0, 1.0);
                painter.end();
            }
        }
        else if (ext == QLatin1String("pdf"))
        {
            QPdfWriter pdf(filePath);
            pdf.setPageSize(QPageSize(QPageSize::A4));
            pdf.setPageOrientation(QPageLayout::Landscape);
            pdf.setResolution(300);
            QPainter painter(&pdf);
            if (!painter.isActive())
            {
                ok = false;
                if (outError) *outError = QStringLiteral("无法写入 PDF 矢量图表：%1").arg(filePath);
            }
            else
            {
                const QRect vp = painter.viewport();
                const double s = std::min(static_cast<double>(vp.width()) / logicalW,
                                          static_cast<double>(vp.height()) / logicalH);
                painter.translate((vp.width() - logicalW * s) * 0.5, (vp.height() - logicalH * s) * 0.5);
                paintBannerAndWidget(painter, s, s);
                painter.end();
            }
        }
        else
        {
            const double sf = std::clamp(scaleFactor, 1.0, 4.0);
            const int pxW = std::clamp(static_cast<int>(std::lround(logicalW * sf)), 320, 7680);
            const int pxH = std::clamp(static_cast<int>(std::lround(logicalH * sf)), 240, 4320);
            QImage img(pxW, pxH, QImage::Format_RGB32);
            img.fill(Qt::white);
            {
                QPainter painter(&img);
                paintBannerAndWidget(painter, static_cast<double>(pxW) / logicalW,
                                     static_cast<double>(pxH) / logicalH);
            }
            QImageWriter writer(filePath);
            if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg"))
                writer.setQuality(96);
            if (!writer.write(img))
            {
                ok = false;
                if (outError) *outError = QStringLiteral("保存图表图片失败：%1").arg(writer.errorString());
            }
        }

        if (needTempResize)
            chartWidget->resize(origSize);
        return ok;
    }

    bool MotionMediaExporter::exportWidgetChartInteractive(
        QWidget* parent,
        QWidget* chartWidget,
        const QString& defaultBaseName,
        const QString& titleBanner)
    {
        QWidget* hostParent = motionDialogParent(parent);
        if (!chartWidget)
            return false;

        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
        const QString suggested = QStringLiteral("%1_%2.png")
                                      .arg(defaultBaseName.trimmed().isEmpty() ? QStringLiteral("motion_chart") : defaultBaseName.trimmed(),
                                           stamp);
        const QString filter = QStringLiteral(
            "高清 PNG 图表 (*.png);;SVG 无损矢量图表 (*.svg);;PDF 矢量文档页 (*.pdf);;JPEG 图像 (*.jpg)");
        const QString savePath = QFileDialog::getSaveFileName(
            hostParent, QStringLiteral("导出分析图表（支持 PNG / SVG 矢量 / PDF）"), suggested, filter);
        if (savePath.isEmpty())
            return false;

        QString err;
        if (!exportWidgetChartToFile(chartWidget, savePath, titleBanner, 2.0, &err))
        {
            if (!isSilentUiMode())
                MechMainWindow::mFramelessMessageBox::warning(hostParent, QStringLiteral("导出图表失败"), err);
            notifyOutputMessage(err, true);
            return false;
        }

        notifyOutputMessage(QStringLiteral("已导出分析图表：%1").arg(savePath), false);
        return true;
    }
} // namespace MxMotionExt
