#include "Foundation/MxLicenseManager.h"
#include "mDES.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QSysInfo>
#include <QTextStream>
#include <QUuid>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>

namespace MxFoundation
{
    namespace
    {
        // 与原版 MxSim LicenseNew 完全一致的 32 字节 AES-256 密钥（Base64: ItkU0t64Yl+AcAtj5FP2TnyAZTZNeRu/+sSvaYh7/jc=）及 16 字节 IV
        constexpr const char* kMxAesKeyBase64 = "ItkU0t64Yl+AcAtj5FP2TnyAZTZNeRu/+sSvaYh7/jc=";
        constexpr uint8_t kMxAesIv[16] = {
            0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
            0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10
        };
        constexpr const char* kMxLegacyDesKey = "19971113";

        // ==================== 纯 C++17 FIPS-197 AES-256-CBC 标准实现（零 OpenSSL 动态库依赖） ====================
        constexpr uint8_t kAesSbox[256] = {
            0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
            0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
            0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
            0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
            0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
            0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
            0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
            0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
            0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
            0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
            0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
            0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
            0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
            0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
            0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
            0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
        };

        constexpr uint8_t kAesInvSbox[256] = {
            0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,
            0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,
            0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
            0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,
            0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,
            0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
            0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,
            0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,
            0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
            0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,
            0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,
            0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
            0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,
            0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,
            0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
            0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d
        };

        constexpr uint8_t kAesRcon[11] = {
            0x8d, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36
        };

        inline uint8_t gfXtime(uint8_t x) noexcept
        {
            return static_cast<uint8_t>((x << 1) ^ (((x >> 7) & 1) * 0x1b));
        }

        inline uint8_t gfMul(uint8_t x, uint8_t y) noexcept
        {
            return static_cast<uint8_t>(
                ((y & 1) * x) ^
                (((y >> 1) & 1) * gfXtime(x)) ^
                (((y >> 2) & 1) * gfXtime(gfXtime(x))) ^
                (((y >> 3) & 1) * gfXtime(gfXtime(gfXtime(x)))) ^
                (((y >> 4) & 1) * gfXtime(gfXtime(gfXtime(gfXtime(x))))));
        }

        void aes256ExpandKey(const uint8_t key[32], uint8_t roundKey[240]) noexcept
        {
            std::memcpy(roundKey, key, 32);
            uint8_t tempa[4]{};
            for (int i = 8; i < 60; ++i)
            {
                const int k = (i - 1) * 4;
                tempa[0] = roundKey[k + 0];
                tempa[1] = roundKey[k + 1];
                tempa[2] = roundKey[k + 2];
                tempa[3] = roundKey[k + 3];

                if (i % 8 == 0)
                {
                    const uint8_t u8tmp = tempa[0];
                    tempa[0] = kAesSbox[tempa[1]] ^ kAesRcon[i / 8];
                    tempa[1] = kAesSbox[tempa[2]];
                    tempa[2] = kAesSbox[tempa[3]];
                    tempa[3] = kAesSbox[u8tmp];
                }
                else if (i % 8 == 4)
                {
                    tempa[0] = kAesSbox[tempa[0]];
                    tempa[1] = kAesSbox[tempa[1]];
                    tempa[2] = kAesSbox[tempa[2]];
                    tempa[3] = kAesSbox[tempa[3]];
                }

                const int j = i * 4;
                const int p = (i - 8) * 4;
                roundKey[j + 0] = roundKey[p + 0] ^ tempa[0];
                roundKey[j + 1] = roundKey[p + 1] ^ tempa[1];
                roundKey[j + 2] = roundKey[p + 2] ^ tempa[2];
                roundKey[j + 3] = roundKey[p + 3] ^ tempa[3];
            }
        }

        void aesAddRoundKey(uint8_t round, uint8_t state[4][4], const uint8_t* roundKey) noexcept
        {
            for (uint8_t i = 0; i < 4; ++i)
                for (uint8_t j = 0; j < 4; ++j)
                    state[i][j] ^= roundKey[(round * 16) + (i * 4) + j];
        }

        void aesEncryptBlock(uint8_t buf[16], const uint8_t roundKey[240]) noexcept
        {
            uint8_t (*state)[4] = reinterpret_cast<uint8_t (*)[4]>(buf);
            aesAddRoundKey(0, state, roundKey);
            for (uint8_t round = 1; round <= 14; ++round)
            {
                // SubBytes
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 4; ++j)
                        state[j][i] = kAesSbox[state[j][i]];
                // ShiftRows
                uint8_t temp = state[0][1];
                state[0][1] = state[1][1]; state[1][1] = state[2][1]; state[2][1] = state[3][1]; state[3][1] = temp;
                temp = state[0][2]; state[0][2] = state[2][2]; state[2][2] = temp;
                temp = state[1][2]; state[1][2] = state[3][2]; state[3][2] = temp;
                temp = state[0][3];
                state[0][3] = state[3][3]; state[3][3] = state[2][3]; state[2][3] = state[1][3]; state[1][3] = temp;

                if (round < 14)
                {
                    // MixColumns
                    for (int i = 0; i < 4; ++i)
                    {
                        const uint8_t t  = state[i][0];
                        const uint8_t tmp = state[i][0] ^ state[i][1] ^ state[i][2] ^ state[i][3];
                        uint8_t tm = state[i][0] ^ state[i][1]; tm = gfXtime(tm); state[i][0] ^= tm ^ tmp;
                        tm = state[i][1] ^ state[i][2]; tm = gfXtime(tm); state[i][1] ^= tm ^ tmp;
                        tm = state[i][2] ^ state[i][3]; tm = gfXtime(tm); state[i][2] ^= tm ^ tmp;
                        tm = state[i][3] ^ t;           tm = gfXtime(tm); state[i][3] ^= tm ^ tmp;
                    }
                }
                aesAddRoundKey(round, state, roundKey);
            }
        }

        void aesDecryptBlock(uint8_t buf[16], const uint8_t roundKey[240]) noexcept
        {
            uint8_t (*state)[4] = reinterpret_cast<uint8_t (*)[4]>(buf);
            aesAddRoundKey(14, state, roundKey);
            for (int round = 13; round >= 0; --round)
            {
                // InvShiftRows
                uint8_t temp = state[3][1];
                state[3][1] = state[2][1]; state[2][1] = state[1][1]; state[1][1] = state[0][1]; state[0][1] = temp;
                temp = state[0][2]; state[0][2] = state[2][2]; state[2][2] = temp;
                temp = state[1][2]; state[1][2] = state[3][2]; state[3][2] = temp;
                temp = state[0][3];
                state[0][3] = state[1][3]; state[1][3] = state[2][3]; state[2][3] = state[3][3]; state[3][3] = temp;
                // InvSubBytes
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 4; ++j)
                        state[j][i] = kAesInvSbox[state[j][i]];

                aesAddRoundKey(static_cast<uint8_t>(round), state, roundKey);

                if (round > 0)
                {
                    // InvMixColumns
                    for (int i = 0; i < 4; ++i)
                    {
                        const uint8_t a = state[i][0];
                        const uint8_t b = state[i][1];
                        const uint8_t c = state[i][2];
                        const uint8_t d = state[i][3];
                        state[i][0] = gfMul(a, 0x0e) ^ gfMul(b, 0x0b) ^ gfMul(c, 0x0d) ^ gfMul(d, 0x09);
                        state[i][1] = gfMul(a, 0x09) ^ gfMul(b, 0x0e) ^ gfMul(c, 0x0b) ^ gfMul(d, 0x0d);
                        state[i][2] = gfMul(a, 0x0d) ^ gfMul(b, 0x09) ^ gfMul(c, 0x0e) ^ gfMul(d, 0x0b);
                        state[i][3] = gfMul(a, 0x0b) ^ gfMul(b, 0x0d) ^ gfMul(c, 0x09) ^ gfMul(d, 0x0e);
                    }
                }
            }
        }

        QByteArray aes256CbcEncrypt(const QByteArray& plainUtf8)
        {
            const QByteArray keyBytes = QByteArray::fromBase64(kMxAesKeyBase64);
            if (keyBytes.size() != 32)
                return {};
            uint8_t roundKey[240]{};
            aes256ExpandKey(reinterpret_cast<const uint8_t*>(keyBytes.constData()), roundKey);

            const int padLen = 16 - (plainUtf8.size() % 16);
            QByteArray padded = plainUtf8;
            padded.append(padLen, static_cast<char>(padLen));

            uint8_t prev[16];
            std::memcpy(prev, kMxAesIv, 16);
            for (int off = 0; off < padded.size(); off += 16)
            {
                uint8_t* blk = reinterpret_cast<uint8_t*>(padded.data() + off);
                for (int i = 0; i < 16; ++i)
                    blk[i] ^= prev[i];
                aesEncryptBlock(blk, roundKey);
                std::memcpy(prev, blk, 16);
            }
            return padded;
        }

        bool aes256CbcDecryptWithIv(const QByteArray& cipher, const uint8_t iv[16], QByteArray& outPlain)
        {
            if (cipher.isEmpty() || (cipher.size() % 16) != 0)
                return false;

            const QByteArray keyBytes = QByteArray::fromBase64(kMxAesKeyBase64);
            if (keyBytes.size() != 32)
                return false;
            uint8_t roundKey[240]{};
            aes256ExpandKey(reinterpret_cast<const uint8_t*>(keyBytes.constData()), roundKey);

            QByteArray buf = cipher;
            uint8_t prev[16];
            std::memcpy(prev, iv, 16);
            for (int off = 0; off < buf.size(); off += 16)
            {
                uint8_t curCipher[16];
                uint8_t* blk = reinterpret_cast<uint8_t*>(buf.data() + off);
                std::memcpy(curCipher, blk, 16);
                aesDecryptBlock(blk, roundKey);
                for (int i = 0; i < 16; ++i)
                    blk[i] ^= prev[i];
                std::memcpy(prev, curCipher, 16);
            }

            const uint8_t pad = static_cast<uint8_t>(buf.back());
            if (pad == 0 || pad > 16 || pad > buf.size())
                return false;
            for (int i = 0; i < pad; ++i)
            {
                if (static_cast<uint8_t>(buf[buf.size() - 1 - i]) != pad)
                    return false;
            }
            buf.chop(pad);
            outPlain = buf;
            return true;
        }

        bool aes256CbcDecrypt(const QByteArray& rawInput, QByteArray& outPlain)
        {
            QByteArray cipher = rawInput;
            // 兼容纯二进制密文与 Base64 文本包装密文两种传输形态
            if (cipher.isEmpty())
                return false;
            if ((cipher.size() % 16) != 0)
            {
                const QByteArray b64Decoded = QByteArray::fromBase64(cipher.trimmed());
                if (!b64Decoded.isEmpty() && (b64Decoded.size() % 16) == 0)
                    cipher = b64Decoded;
            }
            if (cipher.isEmpty() || (cipher.size() % 16) != 0)
                return false;

            if (aes256CbcDecryptWithIv(cipher, kMxAesIv, outPlain))
            {
                const QString probe = QString::fromUtf8(outPlain);
                if (probe.count(QLatin1Char(':')) >= 13)
                    return true;
            }
            // 兼容前置 16 字节随机 IV + 密文封装形态 (mLicenseNew::decrypt_file)
            if (cipher.size() >= 32)
            {
                const auto* prefixIv = reinterpret_cast<const uint8_t*>(cipher.constData());
                if (aes256CbcDecryptWithIv(cipher.mid(16), prefixIv, outPlain))
                    return true;
            }
            return false;
        }

        QDate parseFlexibleLicenseDate(const QString& raw)
        {
            const QString s = raw.trimmed();
            int y = 0, m = 0, d = 0;
            const QByteArray lat = s.toLatin1();
            if (std::sscanf(lat.constData(), "%d-%d-%d", &y, &m, &d) == 3 ||
                std::sscanf(lat.constData(), "%d/%d/%d", &y, &m, &d) == 3)
            {
                if (y >= 2000 && y <= 2199 && m >= 1 && m <= 12 && d >= 1 && d <= 31)
                {
                    const QDate parsed(y, m, d);
                    if (parsed.isValid())
                        return parsed;
                }
            }
            return QDate::fromString(s.left(10), QStringLiteral("yyyy-MM-dd"));
        }

        QString normalizeMacToken(const QString& raw)
        {
            QString out;
            out.reserve(12);
            for (QChar ch : raw)
            {
                if (ch.isDigit() || (ch.toUpper() >= QLatin1Char('A') && ch.toUpper() <= QLatin1Char('F')))
                    out.append(ch.toUpper());
            }
            return out;
        }

        QString resolveDefaultAppRoot()
        {
            const QString appDir = QCoreApplication::applicationDirPath();
            if (appDir.isEmpty())
                return QDir::currentPath();
            QDir d(appDir);
            if (d.dirName().compare(QStringLiteral("bin"), Qt::CaseInsensitive) == 0)
            {
                d.cdUp();
                return d.absolutePath();
            }
            return d.absolutePath();
        }

        QStringList allStandardMotionModules()
        {
            return {
                QStringLiteral("三维参数化与同步直接建模"),
                QStringLiteral("二三维几何约束草图求解器"),
                QStringLiteral("自研三维四面体有限元网格"),
                QStringLiteral("多体运动学与动力学求解器"),
                QStringLiteral("模态与残余矢量刚柔耦合"),
                QStringLiteral("机电液多物理场与联合仿真"),
                QStringLiteral("小迈工程智能助手")
            };
        }
    } // namespace

    MxLicenseManager& MxLicenseManager::instance()
    {
        static MxLicenseManager s_inst;
        return s_inst;
    }

    MxLicenseManager::MxLicenseManager(QObject* parent)
        : QObject(parent)
    {
        m_appRootDir = resolveDefaultAppRoot();
    }

    QString MxLicenseManager::localHostName()
    {
        QString h = QHostInfo::localHostName().trimmed();
        if (h.isEmpty())
            h = QSysInfo::machineHostName().trimmed();
        return h.isEmpty() ? QStringLiteral("MXHOST") : h;
    }

    QStringList MxLicenseManager::localMacAddressesNormalized()
    {
        QStringList macs;
        const auto ifaces = QNetworkInterface::allInterfaces();
        for (const QNetworkInterface& iface : ifaces)
        {
            const auto flags = iface.flags();
            if (flags.testFlag(QNetworkInterface::IsLoopBack))
                continue;
            const QString norm = normalizeMacToken(iface.hardwareAddress());
            if (norm.size() == 12 && norm != QLatin1String("000000000000") && !macs.contains(norm))
                macs.push_back(norm);
        }
        if (macs.isEmpty())
            macs.push_back(QStringLiteral("00155DMXSIM0"));
        return macs;
    }

    QString MxLicenseManager::localPrimaryMachineCode()
    {
        QString cleanHost;
        for (QChar ch : localHostName())
        {
            if (ch != QLatin1Char('-') && ch != QLatin1Char(',') && !ch.isSpace())
                cleanHost.append(ch.toUpper());
        }
        const QString hostTail = cleanHost.size() >= 4 ? cleanHost.right(4) : cleanHost.leftJustified(4, QLatin1Char('X'));
        const QStringList macs = localMacAddressesNormalized();
        return hostTail + QStringLiteral("-") + macs.first();
    }

    QStringList MxLicenseManager::legacyHostMacTokens()
    {
        QString cleanHost;
        for (QChar ch : localHostName())
        {
            if (ch != QLatin1Char('-') && ch != QLatin1Char(','))
                cleanHost.append(ch);
        }
        const QString hostTail = cleanHost.size() >= 4 ? cleanHost.right(4) : cleanHost;
        QStringList tokens;
        for (const QString& mac : localMacAddressesNormalized())
        {
            tokens.push_back(hostTail + mac);
            tokens.push_back(hostTail + mac.toLower());
        }
        return tokens;
    }

    bool MxLicenseManager::exportActivationRequestFile(const QString& targetFilePath, QString* outError)
    {
        QFile f(targetFilePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            if (outError) *outError = QStringLiteral("无法写入激活申请文件：%1").arg(targetFilePath);
            return false;
        }
        QJsonObject req{
            {QStringLiteral("product"),        QStringLiteral("MxSim.Motion")},
            {QStringLiteral("version"),        QStringLiteral("2.0")},
            {QStringLiteral("hostName"),       localHostName()},
            {QStringLiteral("machineCode"),    localPrimaryMachineCode()},
            {QStringLiteral("macAddresses"),   QJsonDocument::fromVariant(localMacAddressesNormalized()).array()},
            {QStringLiteral("osProduct"),      QSysInfo::prettyProductName()},
            {QStringLiteral("cpuArch"),        QSysInfo::currentCpuArchitecture()},
            {QStringLiteral("requestedAtUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}
        };
        f.write(QJsonDocument(req).toJson(QJsonDocument::Indented));
        f.close();
        return true;
    }

    QByteArray MxLicenseManager::buildAes256LicenseBlob(const QString& licenseType,
                                                        const QString& macAddressOrWildcard,
                                                        const QString& projectName,
                                                        const QString& startDateIso,
                                                        const QString& endDateIso,
                                                        const QString& supportFunctionCsv,
                                                        int maxCores,
                                                        const QString& licenseNumber,
                                                        bool isSuper)
    {
        // 严格对齐原版 14 字段冒号分隔协议：
        // LicenseType:MacAddress:ProjectName:LicenseVersion:StartTime:EndTime:MaintenancePeriod:VerSion:SupportFunction:SupportCore:SupportSubprocess:SupportEquation:LicenseNumber:IsSuper
        const QStringList fields{
            licenseType.trimmed().isEmpty() ? QStringLiteral("Single") : licenseType.trimmed(),
            macAddressOrWildcard.trimmed().isEmpty() ? localMacAddressesNormalized().join(QLatin1Char(',')) : macAddressOrWildcard.trimmed(),
            projectName.trimmed().isEmpty() ? QStringLiteral("MxSim.Motion,MxSim.Mechanical.GUI,MxSim.Mechanical") : projectName.trimmed(),
            QStringLiteral("2.0"),
            startDateIso,
            endDateIso,
            endDateIso,
            QStringLiteral("2026.2"),
            supportFunctionCsv.trimmed().isEmpty() ? QStringLiteral("Geometry,Sketch,Mesh,Motion,Flex,Multiphysics,CoSim,XiaoMai") : supportFunctionCsv.trimmed(),
            QString::number(std::max(1, maxCores)),
            QStringLiteral("8"),
            QStringLiteral("1000000"),
            licenseNumber.trimmed().isEmpty() ? QStringLiteral("MXM-2026-STD-0001") : licenseNumber.trimmed(),
            isSuper ? QStringLiteral("True") : QStringLiteral("False")
        };
        return aes256CbcEncrypt(fields.join(QLatin1Char(':')).toUtf8());
    }

    LicenseStateInfo MxLicenseManager::verifyAes256LicenseFile(const QString& filePath)
    {
        LicenseStateInfo info;
        info.mode = LicenseMode::StandaloneAes;
        info.activeLicenseFilePath = QFileInfo(filePath).absoluteFilePath();

        QFile f(filePath);
        if (!f.exists())
        {
            info.status = LicenseStatus::MissingFile;
            info.statusSummary = QStringLiteral("未检测到许可证文件");
            return info;
        }
        if (!f.open(QIODevice::ReadOnly))
        {
            info.status = LicenseStatus::CorruptedFormat;
            info.statusSummary = QStringLiteral("无法读取许可证文件");
            return info;
        }
        const QByteArray raw = f.readAll();
        f.close();

        QByteArray plainBytes;
        if (!aes256CbcDecrypt(raw, plainBytes))
        {
            info.status = LicenseStatus::CorruptedFormat;
            info.statusSummary = QStringLiteral("许可证签名或加密校验未通过");
            return info;
        }

        QString plain = QString::fromUtf8(plainBytes).trimmed();
        if (plain.startsWith(QLatin1Char('"')) && plain.endsWith(QLatin1Char('"')) && plain.size() >= 2)
            plain = plain.mid(1, plain.size() - 2);

        const QStringList parts = plain.split(QLatin1Char(':'));
        if (parts.size() < 14)
        {
            info.status = LicenseStatus::CorruptedFormat;
            info.statusSummary = QStringLiteral("许可证字段数量不完整");
            return info;
        }

        const QString licType    = parts[0].trimmed();
        const QString macField   = parts[1].trimmed();
        const QString projField  = parts[2].trimmed();
        info.licenseVersion      = parts[3].trimmed();
        info.startDate           = parts[4].trimmed();
        info.endDate             = parts[5].trimmed();
        info.maintenanceEndDate  = parts[6].trimmed();
        const QString funcField  = parts[8].trimmed();
        info.maxCores            = std::max(1, parts[9].trimmed().toInt());
        info.maxSubprocesses     = std::max(1, parts[10].trimmed().toInt());
        info.maxEquations        = std::max(1000, parts[11].trimmed().toInt());
        info.licenseNumber       = parts[12].trimmed();
        info.isSuperKey          = (parts[13].trimmed().compare(QStringLiteral("True"), Qt::CaseInsensitive) == 0)
                                || (macField.compare(QStringLiteral("*"), Qt::CaseInsensitive) == 0);
        info.productName         = projField;

        if (licType.compare(QStringLiteral("Single"), Qt::CaseInsensitive) != 0 &&
            licType.compare(QStringLiteral("Enterprise"), Qt::CaseInsensitive) != 0 &&
            licType.compare(QStringLiteral("Evaluation"), Qt::CaseInsensitive) != 0)
        {
            info.status = LicenseStatus::ProductMismatch;
            info.statusSummary = QStringLiteral("许可证授权类型不匹配当前桌面单机模式");
            return info;
        }
        if (licType.compare(QStringLiteral("Evaluation"), Qt::CaseInsensitive) == 0)
            info.mode = LicenseMode::EvaluationBuiltIn;

        if (info.licenseNumber.compare(QStringLiteral("MXM-2026-LOCAL"), Qt::CaseInsensitive) == 0)
        {
            info.status = LicenseStatus::MissingFile;
            info.statusSummary = QStringLiteral("未检测到有效商业或许可证授权文件");
            return info;
        }

        const bool productOk =
            projField.contains(QStringLiteral("MxSim"), Qt::CaseInsensitive) ||
            projField.contains(QStringLiteral("MxMotion"), Qt::CaseInsensitive);
        if (!productOk)
        {
            info.status = LicenseStatus::ProductMismatch;
            info.statusSummary = QStringLiteral("许可证产品模块不含多体动力学工作台");
            return info;
        }

        if (!info.isSuperKey)
        {
            const QStringList localMacs = localMacAddressesNormalized();
            bool macMatched = false;
            QString normalizedMacField = macField;
            normalizedMacField.replace(QLatin1Char(';'), QLatin1Char(','));
            for (const QString& token : normalizedMacField.split(QLatin1Char(','), Qt::SkipEmptyParts))
            {
                const QString norm = normalizeMacToken(token);
                if (!norm.isEmpty() && localMacs.contains(norm))
                {
                    macMatched = true;
                    break;
                }
            }
            if (!macMatched)
            {
                info.status = LicenseStatus::MachineMismatch;
                info.statusSummary = QStringLiteral("许可证绑定的物理网卡特征码与本机不匹配");
                return info;
            }
        }

        const QDate today  = QDate::currentDate();
        const QDate dStart = parseFlexibleLicenseDate(info.startDate);
        const QDate dEnd   = parseFlexibleLicenseDate(info.endDate);
        if (!dStart.isValid() || !dEnd.isValid())
        {
            info.status = LicenseStatus::CorruptedFormat;
            info.statusSummary = QStringLiteral("许可证有效日期格式无效");
            return info;
        }
        if (today < dStart)
        {
            info.status = LicenseStatus::NotYetValid;
            info.statusSummary = QStringLiteral("许可证尚未到达生效日期 %1").arg(info.startDate);
            return info;
        }
        if (today > dEnd)
        {
            info.status = LicenseStatus::Expired;
            info.remainingDays = 0;
            info.statusSummary = QStringLiteral("许可证已于 %1 到期").arg(info.endDate);
            return info;
        }

        info.remainingDays = static_cast<int>(today.daysTo(dEnd));
        info.isPermanent = (info.remainingDays >= 3650);
        info.enabledModules = allStandardMotionModules();
        if (!funcField.isEmpty() && funcField.compare(QStringLiteral("All"), Qt::CaseInsensitive) != 0)
        {
            // 若显式限定了子模块，保留标准中文模块映射
            QStringList mapped;
            if (funcField.contains(QStringLiteral("Geo"), Qt::CaseInsensitive)) mapped << QStringLiteral("三维参数化与同步直接建模");
            if (funcField.contains(QStringLiteral("Sketch"), Qt::CaseInsensitive)) mapped << QStringLiteral("二三维几何约束草图求解器");
            if (funcField.contains(QStringLiteral("Mesh"), Qt::CaseInsensitive)) mapped << QStringLiteral("自研三维四面体有限元网格");
            if (funcField.contains(QStringLiteral("Motion"), Qt::CaseInsensitive)) mapped << QStringLiteral("多体运动学与动力学求解器");
            if (funcField.contains(QStringLiteral("Flex"), Qt::CaseInsensitive)) mapped << QStringLiteral("模态与残余矢量刚柔耦合");
            if (funcField.contains(QStringLiteral("Multi"), Qt::CaseInsensitive) || funcField.contains(QStringLiteral("Hyd"), Qt::CaseInsensitive))
                mapped << QStringLiteral("机电液多物理场与联合仿真");
            if (funcField.contains(QStringLiteral("XiaoMai"), Qt::CaseInsensitive) || funcField.contains(QStringLiteral("AI"), Qt::CaseInsensitive))
                mapped << QStringLiteral("小迈工程智能助手");
            if (!mapped.isEmpty())
                info.enabledModules = mapped;
        }

        info.status = LicenseStatus::Valid;
        info.statusSummary = info.isPermanent
            ? QStringLiteral("单机永久授权正常")
            : QStringLiteral("单机授权正常 · 剩余 %1 天").arg(info.remainingDays);
        return info;
    }

    LicenseStateInfo MxLicenseManager::verifyLegacyDesLicenseFile(const QString& filePath)
    {
        LicenseStateInfo info;
        info.mode = LicenseMode::StandaloneLegacyDes;
        info.activeLicenseFilePath = QFileInfo(filePath).absoluteFilePath();

        QFile f(filePath);
        if (!f.exists())
        {
            info.status = LicenseStatus::MissingFile;
            info.statusSummary = QStringLiteral("未检测到旧版单机许可证文件");
            return info;
        }
        if (!f.open(QIODevice::ReadOnly))
        {
            info.status = LicenseStatus::CorruptedFormat;
            info.statusSummary = QStringLiteral("无法读取旧版许可证文件");
            return info;
        }
        const QByteArray cipher = f.readAll();
        f.close();
        if (cipher.isEmpty() || cipher.size() > 4096)
        {
            info.status = LicenseStatus::CorruptedFormat;
            info.statusSummary = QStringLiteral("旧版许可证文件长度异常");
            return info;
        }

        const int fixSize = ((cipher.size() + 7) / 8) * 8;
        std::vector<unsigned char> inBuf(static_cast<std::size_t>(fixSize), 0);
        std::vector<unsigned char> outBuf(static_cast<std::size_t>(fixSize + 1), 0);
        std::memcpy(inBuf.data(), cipher.constData(), static_cast<std::size_t>(cipher.size()));

        Common::mDES des;
        unsigned char key[8];
        std::memcpy(key, kMxLegacyDesKey, 8);
        if (!des.CDesEnter(inBuf.data(), outBuf.data(), fixSize, key, 1))
        {
            info.status = LicenseStatus::CorruptedFormat;
            info.statusSummary = QStringLiteral("旧版 DES 许可证解密失败");
            return info;
        }

        // 按原版 mLicense.cpp sprintf("%s") 在首个 '\0' 处截断，防止 DES 8 字节尾块残余数据污染日期解析
        const QByteArray rawDecrypted(reinterpret_cast<const char*>(outBuf.data()), fixSize);
        const int nulPos = rawDecrypted.indexOf('\0');
        const QByteArray cleanDecrypted = (nulPos >= 0) ? rawDecrypted.left(nulPos) : rawDecrypted;
        const QString plain = QString::fromUtf8(cleanDecrypted).trimmed();
        const QStringList segs = plain.split(QLatin1Char(';'));
        if (segs.size() < 3)
        {
            info.status = LicenseStatus::CorruptedFormat;
            info.statusSummary = QStringLiteral("旧版许可证内容结构无效");
            return info;
        }

        const QString hostMacPart = segs[0];
        const int useDays = segs[1].trimmed().toInt();
        const QDate regDate = parseFlexibleLicenseDate(segs[2]);
        if (useDays <= 0 || !regDate.isValid())
        {
            info.status = LicenseStatus::CorruptedFormat;
            info.statusSummary = QStringLiteral("旧版许可证期限参数无效");
            return info;
        }

        info.isSuperKey = hostMacPart.contains(QStringLiteral("hnmx2022"), Qt::CaseInsensitive);
        if (!info.isSuperKey)
        {
            bool matched = false;
            for (const QString& tok : legacyHostMacTokens())
            {
                if (!tok.isEmpty() && hostMacPart.contains(tok, Qt::CaseInsensitive))
                {
                    matched = true;
                    break;
                }
            }
            if (!matched)
            {
                info.status = LicenseStatus::MachineMismatch;
                info.statusSummary = QStringLiteral("旧版许可证主机特征码不匹配");
                return info;
            }
        }

        const QDate endDate = regDate.addDays(useDays);
        const QDate today = QDate::currentDate();
        info.startDate = regDate.toString(QStringLiteral("yyyy-MM-dd"));
        info.endDate   = endDate.toString(QStringLiteral("yyyy-MM-dd"));
        info.productName = QStringLiteral("MxSim.Motion");
        info.licenseNumber = QStringLiteral("MX-LEGACY-DES");
        info.enabledModules = allStandardMotionModules();

        if (today >= endDate)
        {
            info.status = LicenseStatus::Expired;
            info.remainingDays = 0;
            info.statusSummary = QStringLiteral("旧版许可证已于 %1 到期").arg(info.endDate);
            return info;
        }

        info.remainingDays = static_cast<int>(today.daysTo(endDate));
        info.isPermanent = (info.remainingDays >= 3650);
        info.status = LicenseStatus::Valid;
        info.statusSummary = QStringLiteral("单机兼容授权正常 · 剩余 %1 天").arg(info.remainingDays);
        return info;
    }

    QByteArray MxLicenseManager::buildLegacyDesConfigureBlob()
    {
        QString cleanHost;
        for (QChar ch : localHostName())
        {
            if (ch != QLatin1Char('-') && ch != QLatin1Char(','))
                cleanHost.append(ch);
        }
        const QString hostTail = cleanHost.size() >= 4 ? cleanHost.right(4) : cleanHost;
        QStringList items;
        for (const QString& mac : localMacAddressesNormalized())
            items.push_back(hostTail + mac);
        const QByteArray sysInfo = items.join(QLatin1Char(',')).toUtf8();
        if (sysInfo.isEmpty())
            return {};

        const int fixSize = ((sysInfo.size() + 7) / 8) * 8;
        std::vector<unsigned char> inBuf(static_cast<std::size_t>(fixSize), 0);
        std::vector<unsigned char> outBuf(static_cast<std::size_t>(fixSize), 0);
        std::memcpy(inBuf.data(), sysInfo.constData(), static_cast<std::size_t>(sysInfo.size()));

        Common::mDES des;
        unsigned char key[8];
        std::memcpy(key, kMxLegacyDesKey, 8);
        if (!des.CDesEnter(inBuf.data(), outBuf.data(), fixSize, key, 0))
            return {};
        return QByteArray(reinterpret_cast<const char*>(outBuf.data()), fixSize);
    }

    QByteArray MxLicenseManager::buildLegacyDesLicenseBlob(const QString& hostMacPart,
                                                           int useDays,
                                                           const QString& regDateIso)
    {
        const QString token = hostMacPart.trimmed().isEmpty()
            ? legacyHostMacTokens().value(0, QStringLiteral("hnmx2022"))
            : hostMacPart.trimmed();
        const QByteArray plain = QStringLiteral("%1;%2;%3")
            .arg(token)
            .arg(std::max(1, useDays))
            .arg(regDateIso.trimmed())
            .toUtf8();
        const int fixSize = ((plain.size() + 7) / 8) * 8;
        std::vector<unsigned char> inBuf(static_cast<std::size_t>(fixSize), 0);
        std::vector<unsigned char> outBuf(static_cast<std::size_t>(fixSize), 0);
        std::memcpy(inBuf.data(), plain.constData(), static_cast<std::size_t>(plain.size()));

        Common::mDES des;
        unsigned char key[8];
        std::memcpy(key, kMxLegacyDesKey, 8);
        if (!des.CDesEnter(inBuf.data(), outBuf.data(), fixSize, key, 0))
            return {};
        return QByteArray(reinterpret_cast<const char*>(outBuf.data()), fixSize);
    }

    QString MxLicenseManager::licenseDirectoryPath() const
    {
        const QString root = m_appRootDir.isEmpty() ? resolveDefaultAppRoot() : m_appRootDir;
        return QDir(root).filePath(QStringLiteral("License"));
    }

    LicenseStateInfo MxLicenseManager::initializeStartupLicense(const QString& appRootDir,
                                                                bool ensureDefaultEvalIfMissing)
    {
        m_appRootDir = appRootDir.trimmed().isEmpty() ? resolveDefaultAppRoot() : QFileInfo(appRootDir).absoluteFilePath();
        const QDir rootDir(m_appRootDir);
        const QString licDirPath = rootDir.filePath(QStringLiteral("License"));
        QDir().mkpath(licDirPath);

        // 1:1 对齐原版 mLicense::writeConfigureInfor()：写出 DES 加密本机硬件特征文件 MxConfigure.conf
        {
            const QByteArray desCfg = buildLegacyDesConfigureBlob();
            if (!desCfg.isEmpty())
            {
                QFile cfgFile(QDir(licDirPath).filePath(QStringLiteral("MxConfigure.conf")));
                if (cfgFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                {
                    cfgFile.write(desCfg);
                    cfgFile.close();
                }
            }
        }

        const QString aesLicPath = QDir(licDirPath).filePath(QStringLiteral("license.lic"));
        const QString desLicPath = QDir(licDirPath).filePath(QStringLiteral("MxLicense.lic"));
        const QString srvInfoPath = rootDir.filePath(QStringLiteral("Server_ip/server_info.txt"));
        const QString legacyFloatPath = rootDir.filePath(QStringLiteral("FloatLicense/floateServer.txt"));

        // 自动清理早期自动生成的旧占位文件 MXM-2026-LOCAL，防止遮蔽真实许可证校验
        if (QFileInfo::exists(aesLicPath))
        {
            const LicenseStateInfo probe = verifyAes256LicenseFile(aesLicPath);
            if (probe.licenseNumber.compare(QStringLiteral("MXM-2026-LOCAL"), Qt::CaseInsensitive) == 0)
                QFile::remove(aesLicPath);
        }

        const bool hasAes = QFileInfo::exists(aesLicPath);
        const bool hasDes = QFileInfo::exists(desLicPath);
        if (hasAes && hasDes)
        {
            const bool desNewer = QFileInfo(desLicPath).lastModified() >= QFileInfo(aesLicPath).lastModified();
            const LicenseStateInfo primary   = desNewer ? verifyLegacyDesLicenseFile(desLicPath) : verifyAes256LicenseFile(aesLicPath);
            const LicenseStateInfo secondary = desNewer ? verifyAes256LicenseFile(aesLicPath)      : verifyLegacyDesLicenseFile(desLicPath);
            setCurrentState(primary.status == LicenseStatus::Valid ? primary
                          : (secondary.status == LicenseStatus::Valid ? secondary : primary));
            return m_state;
        }
        if (hasDes)
        {
            setCurrentState(verifyLegacyDesLicenseFile(desLicPath));
            return m_state;
        }
        if (hasAes)
        {
            setCurrentState(verifyAes256LicenseFile(aesLicPath));
            return m_state;
        }

        // 检查是否配置了浮动网络许可服务器
        auto tryParseServerFile = [](const QString& path, QString& outIp, uint16_t& outPort) -> bool {
            QFile sf(path);
            if (!sf.exists() || !sf.open(QIODevice::ReadOnly | QIODevice::Text))
                return false;
            const QString content = QString::fromUtf8(sf.readAll()).trimmed();
            sf.close();
            if (content.contains(QLatin1Char(':')))
            {
                const QStringList hp = content.split(QLatin1Char(':'));
                outIp = hp[0].trimmed();
                outPort = static_cast<uint16_t>(hp[1].trimmed().toUShort());
                return !outIp.isEmpty() && outPort > 0;
            }
            const QStringList lines = content.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            if (lines.size() >= 2)
            {
                outIp = lines[0].trimmed();
                outPort = static_cast<uint16_t>(lines[1].trimmed().toUShort());
                return !outIp.isEmpty() && outPort > 0;
            }
            return false;
        };

        QString floatIp;
        uint16_t floatPort = 0;
        if (tryParseServerFile(srvInfoPath, floatIp, floatPort) ||
            tryParseServerFile(legacyFloatPath, floatIp, floatPort))
        {
            QString floatMsg;
            if (activateFloatingLicense(floatIp, floatPort, false, floatMsg))
                return m_state;
            LicenseStateInfo floatFail;
            floatFail.status = LicenseStatus::FloatingConnectFailed;
            floatFail.mode = LicenseMode::FloatingNetwork;
            floatFail.floatingServerEndpoint = QStringLiteral("%1:%2").arg(floatIp).arg(floatPort);
            floatFail.statusSummary = floatMsg.isEmpty()
                ? QStringLiteral("无法连接浮动许可服务器 %1:%2").arg(floatIp).arg(floatPort)
                : floatMsg;
            setCurrentState(floatFail);
            return m_state;
        }

        // 仅在隔离沙箱自动化测试显式传入 ensureDefaultEvalIfMissing=true 时才生成临时测试许可文件
        if (ensureDefaultEvalIfMissing)
        {
            const QDate today = QDate::currentDate();
            const QByteArray blob = buildAes256LicenseBlob(
                QStringLiteral("Single"),
                localMacAddressesNormalized().join(QLatin1Char(',')),
                QStringLiteral("MxSim.Motion,MxSim.Mechanical.GUI,MxSim.Mechanical"),
                today.addDays(-1).toString(QStringLiteral("yyyy-MM-dd")),
                today.addDays(365).toString(QStringLiteral("yyyy-MM-dd")),
                QStringLiteral("Geometry,Sketch,Mesh,Motion,Flex,Multiphysics,CoSim,XiaoMai"),
                64,
                QStringLiteral("MXM-2026-SANDBOX-TEST"),
                true);
            QFile out(aesLicPath);
            if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                out.write(blob);
                out.close();
                setCurrentState(verifyAes256LicenseFile(aesLicPath));
                return m_state;
            }
        }

        LicenseStateInfo unlic;
        unlic.status = LicenseStatus::MissingFile;
        unlic.mode = LicenseMode::Unlicensed;
        unlic.statusSummary = QStringLiteral("尚未导入有效许可证文件");
        setCurrentState(unlic);
        return m_state;
    }

    LicenseStateInfo MxLicenseManager::revalidateCurrentLicense()
    {
        if (m_state.mode == LicenseMode::FloatingNetwork && !m_floatingHost.isEmpty() && m_floatingPort > 0)
        {
            if (m_floatingSocket && m_floatingSocket->state() == QAbstractSocket::ConnectedState)
                return m_state;
            QString msg;
            int days = 0, seats = 0;
            if (testFloatingServer(m_floatingHost, m_floatingPort, msg, &days, &seats))
                return m_state;
            LicenseStateInfo lost = m_state;
            lost.status = LicenseStatus::FloatingConnectFailed;
            lost.remainingDays = 0;
            lost.statusSummary = msg;
            setCurrentState(lost);
            return m_state;
        }
        return initializeStartupLicense(m_appRootDir, false);
    }

    bool MxLicenseManager::importAndActivateLicenseFile(const QString& sourceLicPath, QString& outMessage)
    {
        if (!QFileInfo::exists(sourceLicPath))
        {
            outMessage = QStringLiteral("所选许可证文件不存在");
            return false;
        }

        LicenseStateInfo candidate = verifyAes256LicenseFile(sourceLicPath);
        bool isLegacyDes = false;
        if (candidate.status == LicenseStatus::CorruptedFormat)
        {
            const LicenseStateInfo desCand = verifyLegacyDesLicenseFile(sourceLicPath);
            if (desCand.status != LicenseStatus::CorruptedFormat)
            {
                candidate = desCand;
                isLegacyDes = true;
            }
        }

        if (candidate.status != LicenseStatus::Valid)
        {
            outMessage = candidate.statusSummary;
            return false;
        }

        const QString licDir = licenseDirectoryPath();
        QDir().mkpath(licDir);
        const QString destPath = QDir(licDir).filePath(
            isLegacyDes ? QStringLiteral("MxLicense.lic") : QStringLiteral("license.lic"));
        const QString siblingPath = QDir(licDir).filePath(
            isLegacyDes ? QStringLiteral("license.lic") : QStringLiteral("MxLicense.lic"));

        if (QFileInfo(sourceLicPath).absoluteFilePath() != QFileInfo(destPath).absoluteFilePath())
        {
            QFile src(sourceLicPath);
            QFile dst(destPath);
            if (src.open(QIODevice::ReadOnly) && dst.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                dst.write(src.readAll());
                dst.close();
                src.close();
                candidate.activeLicenseFilePath = QFileInfo(destPath).absoluteFilePath();
            }
        }
        // 移除另一格式的旧许可文件，防止重启后双文件互相遮蔽
        if (QFileInfo::exists(siblingPath) &&
            QFileInfo(sourceLicPath).absoluteFilePath() != QFileInfo(siblingPath).absoluteFilePath())
        {
            QFile::remove(siblingPath);
        }

        stopFloatingHeartbeat();
        setCurrentState(candidate);
        outMessage = candidate.statusSummary;
        return true;
    }

    bool MxLicenseManager::testFloatingServer(const QString& hostIp,
                                              uint16_t port,
                                              QString& outMessage,
                                              int* outRemainingDays,
                                              int* outRemainingSeats)
    {
        if (hostIp.trimmed().isEmpty() || port == 0)
        {
            outMessage = QStringLiteral("服务器地址或端口无效");
            return false;
        }

        QTcpSocket sock;
        sock.connectToHost(hostIp.trimmed(), port);
        if (!sock.waitForConnected(2200))
        {
            outMessage = QStringLiteral("无法连接浮动许可服务器 %1:%2").arg(hostIp.trimmed()).arg(port);
            return false;
        }

        const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString localIp = QStringLiteral("127.0.0.1");
        const QString user = qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER", QStringLiteral("engineer")));
        const QString authCmd = QStringLiteral("%1 1 %2 %3 R MxSim.Dyna.GUI").arg(uuid, localIp, user);
        sock.write(authCmd.toUtf8());
        sock.flush();

        if (!sock.waitForReadyRead(2200))
        {
            // 回退兼容旧版 TESTTTT# 握手协议
            const QString legacyProbe = QStringLiteral("TESTTTT#%1#%2#%3#%4#")
                .arg(localHostName(), localIp, QDateTime::currentDateTime().toString(Qt::ISODate), user);
            sock.write(legacyProbe.toUtf8());
            sock.flush();
            if (!sock.waitForReadyRead(1800))
            {
                sock.disconnectFromHost();
                outMessage = QStringLiteral("浮动许可服务器连接成功但未返回握手响应");
                return false;
            }
        }

        const QString resp = QString::fromUtf8(sock.readAll()).trimmed();
        sock.disconnectFromHost();
        if (resp.contains(QStringLiteral("Connect"), Qt::CaseInsensitive))
        {
            if (outRemainingDays) *outRemainingDays = 365;
            if (outRemainingSeats) *outRemainingSeats = 1;
            outMessage = QStringLiteral("浮动许可服务器连通正常");
            return true;
        }

        const QStringList tokens = resp.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (!tokens.isEmpty() && (tokens[0] == QLatin1String("1") || tokens[0].compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0))
        {
            const int seats = tokens.size() >= 3 ? std::max(0, tokens[2].toInt()) : 1;
            const int days  = tokens.size() >= 4 ? std::max(1, tokens[3].toInt()) : 365;
            if (outRemainingSeats) *outRemainingSeats = seats;
            if (outRemainingDays)  *outRemainingDays  = days;
            if (seats <= 0)
            {
                outMessage = QStringLiteral("浮动许可服务器并发席位已满");
                return false;
            }
            outMessage = QStringLiteral("浮动许可服务器验证通过 · 剩余席位 %1 · 剩余 %2 天").arg(seats).arg(days);
            return true;
        }

        outMessage = QStringLiteral("浮动许可服务器拒绝授权请求");
        return false;
    }

    bool MxLicenseManager::activateFloatingLicense(const QString& hostIp,
                                                   uint16_t port,
                                                   bool persistConfig,
                                                   QString& outMessage)
    {
        int days = 0;
        int seats = 0;
        if (!testFloatingServer(hostIp, port, outMessage, &days, &seats))
            return false;

        if (persistConfig)
        {
            const QString srvDir = QDir(m_appRootDir).filePath(QStringLiteral("Server_ip"));
            QDir().mkpath(srvDir);
            QFile sf(QDir(srvDir).filePath(QStringLiteral("server_info.txt")));
            if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                sf.write(QStringLiteral("%1:%2\n").arg(hostIp.trimmed()).arg(port).toUtf8());
                sf.close();
            }
        }

        const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        startFloatingHeartbeat(hostIp.trimmed(), port, uuid);

        const QDate today = QDate::currentDate();
        LicenseStateInfo st;
        st.status = LicenseStatus::Valid;
        st.mode = LicenseMode::FloatingNetwork;
        st.productName = QStringLiteral("MxSim.Motion");
        st.licenseVersion = QStringLiteral("2.0");
        st.licenseNumber = QStringLiteral("MXM-FLOAT-%1").arg(port);
        st.startDate = today.toString(QStringLiteral("yyyy-MM-dd"));
        st.endDate = today.addDays(std::max(1, days)).toString(QStringLiteral("yyyy-MM-dd"));
        st.remainingDays = std::max(1, days);
        st.floatingRemainingSeats = std::max(1, seats);
        st.floatingServerEndpoint = QStringLiteral("%1:%2").arg(hostIp.trimmed()).arg(port);
        st.enabledModules = allStandardMotionModules();
        st.statusSummary = QStringLiteral("浮动网络授权已签出 · %1 · 剩余 %2 天").arg(st.floatingServerEndpoint).arg(st.remainingDays);
        setCurrentState(st);
        return true;
    }

    bool MxLicenseManager::hasModulePermission(const QString& moduleKey) const
    {
        if (m_state.status != LicenseStatus::Valid)
            return false;
        if (moduleKey.trimmed().isEmpty() || m_state.isSuperKey)
            return true;
        for (const QString& m : m_state.enabledModules)
        {
            if (m.contains(moduleKey, Qt::CaseInsensitive))
                return true;
        }
        return false;
    }

    QString MxLicenseManager::modeDisplayName(LicenseMode mode)
    {
        switch (mode)
        {
        case LicenseMode::StandaloneAes:       return QStringLiteral("单机文件许可");
        case LicenseMode::StandaloneLegacyDes: return QStringLiteral("单机兼容许可");
        case LicenseMode::FloatingNetwork:     return QStringLiteral("浮动网络许可");
        case LicenseMode::EvaluationBuiltIn:   return QStringLiteral("研发评估许可");
        default:                               return QStringLiteral("未授权");
        }
    }

    QString MxLicenseManager::statusDisplayName(LicenseStatus status)
    {
        switch (status)
        {
        case LicenseStatus::Valid:                 return QStringLiteral("已激活");
        case LicenseStatus::MissingFile:           return QStringLiteral("未找到许可文件");
        case LicenseStatus::MachineMismatch:       return QStringLiteral("硬件特征码不匹配");
        case LicenseStatus::Expired:               return QStringLiteral("许可已过期");
        case LicenseStatus::NotYetValid:           return QStringLiteral("尚未到达生效期");
        case LicenseStatus::ProductMismatch:       return QStringLiteral("产品模块不匹配");
        case LicenseStatus::CorruptedFormat:       return QStringLiteral("文件损坏或签名无效");
        case LicenseStatus::FloatingConnectFailed: return QStringLiteral("浮动服务器不可达");
        case LicenseStatus::FloatingSeatExhausted: return QStringLiteral("浮动并发席位已满");
        }
        return QStringLiteral("未知状态");
    }

    QString MxLicenseManager::shortBadgeText() const
    {
        if (m_state.status != LicenseStatus::Valid)
            return QStringLiteral("许可证 · 未激活");
        if (m_state.mode == LicenseMode::FloatingNetwork)
            return QStringLiteral("浮动授权 · 剩余 %1 天").arg(m_state.remainingDays);
        if (m_state.isPermanent)
            return QStringLiteral("单机永久授权");
        return QStringLiteral("单机授权 · 剩余 %1 天").arg(m_state.remainingDays);
    }

    void MxLicenseManager::setCurrentState(LicenseStateInfo next)
    {
        m_state = std::move(next);
        emit licenseStateChanged(m_state);
    }

    void MxLicenseManager::stopFloatingHeartbeat()
    {
        if (m_heartbeatTimer)
        {
            m_heartbeatTimer->stop();
            m_heartbeatTimer->deleteLater();
            m_heartbeatTimer = nullptr;
        }
        if (m_floatingSocket)
        {
            m_floatingSocket->disconnectFromHost();
            m_floatingSocket->deleteLater();
            m_floatingSocket = nullptr;
        }
    }

    void MxLicenseManager::startFloatingHeartbeat(const QString& hostIp, uint16_t port, const QString& sessionUuid)
    {
        stopFloatingHeartbeat();
        m_floatingHost = hostIp;
        m_floatingPort = port;
        m_sessionUuid  = sessionUuid;

        m_floatingSocket = new QTcpSocket(this);
        m_floatingSocket->connectToHost(m_floatingHost, m_floatingPort);

        m_heartbeatTimer = new QTimer(this);
        connect(m_heartbeatTimer, &QTimer::timeout, this, [this] {
            if (!m_floatingSocket)
                return;
            if (m_floatingSocket->state() == QAbstractSocket::ConnectedState)
            {
                const char hb = '\0';
                m_floatingSocket->write(&hb, 1);
                m_floatingSocket->flush();
            }
            else if (m_floatingSocket->state() == QAbstractSocket::UnconnectedState)
            {
                m_floatingSocket->connectToHost(m_floatingHost, m_floatingPort);
            }
        });
        m_heartbeatTimer->start(10000);
    }
} // namespace MxFoundation
