#include "mIMxdbFile1.h"
#include "mPostBridgeAttach.h"   // registerPostBridgeValueSelection（V2 值选择登记）
#include "PostBridge/PostCorpusQuery.h" // X1 1d-B：q 薄壳（read* 族节点域换算/单元行表）
#include <map>
#include <memory>

#include <QFile>
#include <QFileInfo>
#include <QFileInfoList>
#include <QVector>
#include <QVector3D>
#include <QMutex>
#include <QtConcurrent/QtConcurrent>
#include <math.h>
#include <QSet>
#include <QHash>
#include <QApplication>
#include <iostream>
#include <fstream>
#include <filesystem>

#include "MxdbReaderCore/MxdbReaderBase.h"
#include "MxdbReaderCore/ProductLineMxdbReaders.h"
#include "MxdbReaderCore/NewSingleMxdbReader.h"
#include "MxdbReaderCore/NewFormatMxdbReader.h"
#include "MxdbReaderCore/MxdbModelData.h"

#include "mElementFunction.h"
#include "mIOFileManager.h"
#include "mBasicEnum.h"
#include "mGlobalSignals.h"
#include "mElementFunction.h"
#include "mAppConfiguration.h"
#include "LowCPlusDefine.h"


#define optimazation false

#include <QDateTime>
#include <QMatrix4x4>
#include "mOtherFunction.h"

//解决中文乱码
#pragma execution_character_set("utf-8")

using namespace MxFunctions;
using namespace std;
using namespace MIOFile;
using namespace mxr;
using namespace PostData;
using namespace MechPreData;

QMutex postmutex;
namespace MIOFile
{
    using namespace MxdbReader;

    mIMxdbFile1::mIMxdbFile1()
    {
        _productLine = 0;  // 初始化为0，确保createMxdbReaderForFile中重新检测
        //setAutoDelete(true);
    }

    mIMxdbFile1::mIMxdbFile1(const QString& initfile, const QStringList& filenames, QObject* parent) :QThread(parent)
    {
        _initFileName = initfile;
        _frameFiles = filenames;

        QFileInfo finfo(initfile);
        if (finfo.exists())
        {
            _fileSize = finfo.size();
        }

        //setAutoDelete(true);
    }

    mIMxdbFile1::~mIMxdbFile1() {}

    QString mIMxdbFile1::getPostDataName()
    {
        return _postDataName;
    }

    void mIMxdbFile1::setOutputFile(bool flag)
    {
        _outputFile = flag;
    }

    void mIMxdbFile1::setAIStatus(bool flag)
    {
        _isAI = flag;
    }

    QVector3D mIMxdbFile1::transVector(const QVector3D& x, const QVector3D& a, const QVector3D& b, const QVector3D& c)
    {
        QVector3D i = b - a;
        QVector3D j = c - a;
        QVector3D k = i.crossProduct(i, j);        // 右手坐标系，如果是左手调换i、j位置

        QMatrix4x4 A(i.x(), j.x(), k.x(), 0.0,
            i.y(), j.y(), k.y(), 0.0,
            i.z(), j.z(), k.z(), 0.0,
            0.0, 0.0, 0.0, 1.0);
        A = A.inverted();

        QVector4D x4(x, 1.0);
        x4 = A * x4;

        return x4.toVector3D();
    }

    struct MessageThrottler {
        QHash<int, int> count;
        QHash<int, qint64> lastSentMs;

        bool shouldSend(MxdbMessageCode code) {
            const int key = static_cast<int>(code);
            ++count[key];
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (code == MxdbMessageCode::ElementTypeUnknown || code == MxdbMessageCode::ElementTypeEmpty) {
                if (count[key] == 1 || count[key] % 100 == 0 || (now - lastSentMs.value(key, 0)) > 500) {
                    lastSentMs[key] = now;
                    return true;
                }
                return false;
            }
            lastSentMs[key] = now;
            return true;
        }

        QString appendCount(MxdbMessageCode code, const QString& msg) {
            if (code == MxdbMessageCode::ElementTypeUnknown || code == MxdbMessageCode::ElementTypeEmpty) {
                const int total = count.value(static_cast<int>(code), 0);
                if (total > 1) {
                    return msg + QStringLiteral(" (已累计%1次)").arg(total);
                }
            }
            return msg;
        }
    };

    static QString translateMxdbMessage(MxdbMessageCode code, const std::vector<std::string>& args)
    {
        const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
        switch (code) {
        case MxdbMessageCode::ReadingModelData:
            return isChinese ? QStringLiteral("正在读取模型数据...") : QStringLiteral("Reading model data...");
        case MxdbMessageCode::ReadingResultFrameVariables:
            return isChinese ? QStringLiteral("正在读取结果帧变量信息...") : QStringLiteral("Reading variable information from result frame...");
        case MxdbMessageCode::ResultFrameReadSuccess:
            return isChinese ? QStringLiteral("结果帧文件数据读取成功！") : QStringLiteral("The result frame file data is read successfully!");
        case MxdbMessageCode::FileNotFound:
            return isChinese ? QString("文件%1不存在！").arg(QString::fromStdString(args.empty() ? std::string() : args[0])) : QString("File %1 does not exist!").arg(QString::fromStdString(args.empty() ? std::string() : args[0]));
        case MxdbMessageCode::FileOpenFailed:
            return isChinese ? QString("文件%1打开失败！").arg(QString::fromStdString(args.empty() ? std::string() : args[0])) : QString("File %1 open failed!").arg(QString::fromStdString(args.empty() ? std::string() : args[0]));
        case MxdbMessageCode::FileVersionInvalid:
            return isChinese ? QString("文件%1版本错误！").arg(QString::fromStdString(args.empty() ? std::string() : args[0])) : QString("File %1 version error!").arg(QString::fromStdString(args.empty() ? std::string() : args[0]));
        case MxdbMessageCode::NodeCountZero:
            return isChinese ? QStringLiteral("节点总数为0！") : QStringLiteral("The total number of nodes is 0!");
        case MxdbMessageCode::PartCountZero:
            return isChinese ? QStringLiteral("部件总数为0！") : QStringLiteral("The total part number of nodes is 0!");
        case MxdbMessageCode::PartCount:
            return isChinese ? QString("部件数：%1！").arg(QString::fromStdString(args.empty() ? std::string() : args[0])) : QString("Part Number:%1").arg(QString::fromStdString(args.empty() ? std::string() : args[0]));
        case MxdbMessageCode::ReadingPartInfo:
            return isChinese ? QString("正在读取零件%1信息！").arg(QString::fromStdString(args.empty() ? std::string() : args[0])) : QString("Reading information for part %1!").arg(QString::fromStdString(args.empty() ? std::string() : args[0]));
        case MxdbMessageCode::ElementTypeUnknown:
            return isChinese ? QString("不存在的单元类型为 (%1); 第%2个零件(%3)的第%4个单元")
                .arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
                .arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()))
                .arg(QString::fromStdString(args.size() > 2 ? args[2] : std::string()))
                .arg(QString::fromStdString(args.size() > 3 ? args[3] : std::string()))
                : QString("Unknown element type (%1); part %2 (%3), element %4")
                .arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
                .arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()))
                .arg(QString::fromStdString(args.size() > 2 ? args[2] : std::string()))
                .arg(QString::fromStdString(args.size() > 3 ? args[3] : std::string()));
        case MxdbMessageCode::ElementTypeEmpty:
            return isChinese ? QString("单元类型为空; 第%1个零件(%2)的第%3个单元")
                .arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
                .arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()))
                .arg(QString::fromStdString(args.size() > 2 ? args[2] : std::string()))
                : QString("Element type is empty; part %1 (%2), element %3")
                .arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
                .arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()))
                .arg(QString::fromStdString(args.size() > 2 ? args[2] : std::string()));
        case MxdbMessageCode::CountOutOfRange:
            return isChinese ? QString("结果文件数据块%1的数量%2非法（超出文件剩余字节），文件可能已损坏！")
                .arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
                .arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()))
                : QString("Result file block %1 count %2 is invalid (exceeds remaining file bytes); the file may be corrupted!")
                .arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
                .arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()));
        default:
            // 库内通用告警（code=None）的文案放在 args[0]：透出给输出窗口，避免
            // 集合块错位、objectCount 语义兼容等告警被静默吞掉
            if (!args.empty() && !args[0].empty())
                return QString::fromStdString(args[0]);
            return QString();
        }
    }

    // 损坏文件防御类报错：按当前界面语言输出到输出窗口（错误级别）
    static void reportCorruptFileReadMessage(const QString& chinese, const QString& english)
    {
        if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
            mGlobalSignals::getInstance()->outputMessageSig(2, chinese, true);
        else
            mGlobalSignals::getInstance()->outputMessageSig(2, english, true);
    }

    // 当调用者没有设置产品线时，根据文件内容自动判断。
    // 对于 v05/v06，显式使用单精度坐标，隐式/电机使用双精度坐标，
    // 通过比较两种精度下解析出的 partCount 与第一个部件名的有效性来决策。
    static int detectProductLine(const QString& fname)
    {
        QFile file(fname);
        if (!file.open(QIODevice::ReadOnly))
            return 0;

        uint32_t version = 0;
        file.read(reinterpret_cast<char*>(&version), sizeof(uint32_t));
        // 只有 v05/v06 需要通过精度区分产品线；更早版本统一走隐式（双精度）
        if (version < 0xA1B1C105 || version > 0xA1B1C106)
            return 0;

        const qint64 fileSize = file.size();
        file.seek(4); // skip version

        int nodeCount = 0;
        file.read(reinterpret_cast<char*>(&nodeCount), sizeof(int));
        if (nodeCount <= 0 || nodeCount > 100000000) return 0;

        const qint64 floatPos = 8 + static_cast<qint64>(nodeCount) * (4 + 3 * 4);
        const qint64 doublePos = 8 + static_cast<qint64>(nodeCount) * (4 + 3 * 8);

        auto isValidPartName = [](QFile& stream, qint64 pos, qint64 fileSize) -> bool {
            if (pos < 0 || pos + 4 + 64 > fileSize) return false;
            stream.seek(pos);
            int partCount = 0;
            stream.read(reinterpret_cast<char*>(&partCount), sizeof(int));
            if (partCount <= 0 || partCount > 100000) return false;
            char name[64] = {};
            stream.read(name, 64);
            // 要求前几个字节为可见 ASCII/GBK 或英文，且不全为 0
            bool hasNonZero = false;
            bool allPrintable = true;
            for (int i = 0; i < 64; ++i) {
                if (name[i] != '\0') hasNonZero = true;
                // 允许可见 ASCII 和中文字节（>127）；空字节只出现在末尾
                if (name[i] != '\0' && static_cast<unsigned char>(name[i]) < 32 &&
                    static_cast<unsigned char>(name[i]) != 0x09) {
                    allPrintable = false;
                    break;
                }
            }
            return hasNonZero && allPrintable;
            };

        const bool floatValid = isValidPartName(file, floatPos, fileSize);
        const bool doubleValid = isValidPartName(file, doublePos, fileSize);

        if (floatValid && !doubleValid) return 1;      // 显式
        if (!floatValid && doubleValid) return 0;      // 隐式/电机（保持默认）
        if (floatValid && doubleValid) {
            // 两种精度都解析出有效结构，取 partCount 较小/更合理的那个
            file.seek(floatPos);
            int floatPartCount = 0;
            file.read(reinterpret_cast<char*>(&floatPartCount), sizeof(int));
            file.seek(doublePos);
            int doublePartCount = 0;
            file.read(reinterpret_cast<char*>(&doublePartCount), sizeof(int));
            return floatPartCount <= doublePartCount ? 1 : 0;
        }
        return 0;
    }

    // detectProductLine 需开文件按两种坐标精度试算；按需读取（点击云图节点等）每次
    // 新建 mIMxdbFile1 实例，实例级 _productLine 防重不生效，故按文件路径做进程级缓存，
    // 并以 size/mtime 校验兜底同名文件被覆盖的情况。
    struct ProductLineCacheEntry
    {
        int productLine = 0;
        qint64 size = -1;
        qint64 mtimeMSecs = 0;
    };
    QHash<QString, ProductLineCacheEntry> g_productLineCacheByFile;
    QMutex g_productLineCacheMutex;

    static bool lookupProductLineCache(const QString& fname, int& productLineOut)
    {
        QFileInfo fi(fname);
        if (!fi.exists())
            return false;
        QMutexLocker lock(&g_productLineCacheMutex);
        const auto it = g_productLineCacheByFile.constFind(fname);
        if (it == g_productLineCacheByFile.constEnd())
            return false;
        if (it->size != fi.size() || it->mtimeMSecs != fi.lastModified().toMSecsSinceEpoch())
            return false;
        productLineOut = it->productLine;
        return true;
    }

    static void storeProductLineCache(const QString& fname, int productLine)
    {
        QFileInfo fi(fname);
        if (!fi.exists())
            return;
        QMutexLocker lock(&g_productLineCacheMutex);
        g_productLineCacheByFile[fname] = { productLine, fi.size(), fi.lastModified().toMSecsSinceEpoch() };
    }

    static int detectProductLineCached(const QString& fname)
    {
        if (fname.isEmpty())
            return 0;
        int cached = 0;
        if (lookupProductLineCache(fname, cached))
            return cached;
        const int productLine = detectProductLine(fname);
        storeProductLineCache(fname, productLine);
        return productLine;
    }

    std::unique_ptr<MxdbReaderBase> mIMxdbFile1::createMxdbReader(std::ifstream& fs, uint32_t version) const
    {
        if (version == 0xA1B1C201 || version == 0xA1B1C202)
            return std::make_unique<NewSingleMxdbReader>(fs);
        // 新版记录式格式（601/602）与产品线无关，直接构造（否则 fileName 为空时
        // version 透传断链会误入产品线 reader）
        if (version == 0xA1B1C601 || version == 0xA1B1C602)
            return std::make_unique<NewFormatMxdbReader>(fs);
        return createMxdbReaderForFile(fs, QString());
    }

    std::unique_ptr<MxdbReaderBase> mIMxdbFile1::createMxdbReaderForFile(std::ifstream& fs, const QString& fileName) const
    {
        int productLine = _productLine;
        // 按需读取时若未设置产品线，根据初始帧自动判断（显式 v05+ 为单精度）。
        if (productLine == 0)
        {
            // 优先使用导入时一起传入的初始帧文件名。
            QString initFileName = _initFileName;
            if (!initFileName.isEmpty())
            {
                productLine = detectProductLineCached(initFileName);
            }

            // 兜底：仍用当前文件做一次启发式判断（对.mxdb0有效）
            if (productLine == 0 && !fileName.isEmpty())
            {
                productLine = detectProductLineCached(fileName);
            }
        }

        uint32_t version = 0;
        if (!fileName.isEmpty())
        {
            std::ifstream versionStream;
#ifdef _WIN32
            versionStream.open(fileName.toStdWString(), std::ios::in | std::ios::binary);
#else
            versionStream.open(fileName.toLocal8Bit().constData(), std::ios::in | std::ios::binary);
#endif
            if (versionStream)
            {
                int v = 0;
                versionStream.read(reinterpret_cast<char*>(&v), sizeof(int));
                version = static_cast<uint32_t>(v);
            }
        }

        std::unique_ptr<MxdbReaderBase> reader;
        if (version == 0xA1B1C201 || version == 0xA1B1C202) {
            reader = std::make_unique<NewSingleMxdbReader>(fs);
        }
        else {
            MxdbProductLine line = MxdbProductLine::Implicit;
            if (productLine == 1)
                line = MxdbProductLine::Explicit;
            else if (productLine == 2)
                line = MxdbProductLine::Motor;
            reader = MxdbReader::createMxdbReader(fs, line, version);
        }

        static MessageThrottler throttler;
        reader->setMessageCallback([](MxdbMessageLevel level, MxdbMessageCode code, const std::vector<std::string>& args) {
            // 不输出“正在读取每个部件信息”的提示，避免部件多时刷屏
            if (level == MxdbMessageLevel::Info && code == MxdbMessageCode::ReadingPartInfo) return;

            const QString msg = translateMxdbMessage(code, args);
            if (msg.isEmpty()) return;

            // 对按单元触发的错误消息进行限流/聚合
            if (level == MxdbMessageLevel::Error &&
                (code == MxdbMessageCode::ElementTypeUnknown || code == MxdbMessageCode::ElementTypeEmpty)) {
                if (!throttler.shouldSend(code)) return;
                const QString formatted = throttler.appendCount(code, msg);
                mGlobalSignals::getInstance()->outputMessageSig(2, formatted, true);
                return;
            }

            int messageType = 0;
            if (level == MxdbMessageLevel::Warning)
                messageType = 1;
            else if (level == MxdbMessageLevel::Error)
                messageType = 2;
            mGlobalSignals::getInstance()->outputMessageSig(messageType, msg, true);
            });

        return reader;
    }

    MxdbReader::MxdbVariable mIMxdbFile1::convertToMxdbVariable(const MxFrameVarInfo& info) const
    {
        MxdbReader::MxdbVariable var;
        var.resultType = 0;
        var.name = info.varName.toStdString();
        var.varType = info.varType;
        var.componentCount = info.nCompo;
        var.isMag = info.isMag;
        var.varByte = info.varByte;

        const int shapeCount = info.varCount;
        var.shapes.resize(shapeCount);
        for (int s = 0; s < shapeCount; ++s) {
            const int layerCount = info.varLayer.at(s);
            var.shapes[s].layers.resize(layerCount);
            for (int l = 0; l < layerCount; ++l) {
                if (l < info.varLayerNames1.at(s).size())
                    var.shapes[s].layers[l].name = info.varLayerNames1.at(s).at(l).toStdString();
            }
        }

        const int compoCount = info.compoNames.size();
        var.components.resize(compoCount);
        for (int c = 0; c < compoCount; ++c) {
            var.components[c].name = info.compoNames.at(c).toStdString();
            var.components[c].isComplex = info.compoComplex.value(info.compoNames.at(c), false);
        }

        return var;
    }

    MxdbReader::MxdbReaderBase* mIMxdbFile1::ensureFrameReader(const QString& frameFile)
    {
        if (_frameReader && _frameReaderFile == frameFile)
            return _frameReader.get();
        std::unique_ptr<MxdbReaderBase> reader = createMxdbReaderForFile(_frameStream, frameFile);
        if (!reader || !reader->open(frameFile.toStdWString()))
        {
            _frameReader.reset();
            _frameReaderFile.clear();
            return nullptr;
        }
        _frameReader = std::move(reader);
        _frameReaderFile = frameFile;
        return _frameReader.get();
    }

    bool mIMxdbFile1::readVariableValuesHelper(
        const QString& frameFile,
        const MxFrameVarInfo& varInfo,
        const std::vector<int>& entityIds,
        std::vector<MxdbReader::MxdbVariableValue>& outValues)
    {
        MxdbReaderBase* reader = ensureFrameReader(frameFile);
        if (reader == nullptr) {
            qWarning() << "mIMxdbFile1::readVariableValuesHelper: failed to open" << frameFile;
            return false;
        }

        // 导入时解析的元信息已含值区偏移（_varByte），按偏移直接读值，
        // 避免每次按需读取都 readResultFrame 全帧重解析（与 readElementNodeFaceValuesHelper 同一模式）
        if (varInfo.varByte > 0) {
            MxdbReader::MxdbVariable var = convertToMxdbVariable(varInfo);
            try {
                outValues = reader->readVariableValues(var, entityIds);
            } catch (const std::exception& e) {
                // 损坏文件可抛 bad_alloc 等（垃圾 entityCount 触发超大分配）；判损坏报错而非让按需读取崩溃
                qWarning() << "mIMxdbFile1::readVariableValuesHelper: readVariableValues exception:" << e.what();
                reportCorruptFileReadMessage(
                    QString("变量%1数值段读取异常（%2），文件可能已损坏！").arg(varInfo.varName).arg(e.what()),
                    QString("Variable %1 value block read exception (%2); the file may be corrupted!").arg(varInfo.varName).arg(e.what()));
                return false;
            }
            if (!outValues.empty())
                return true;
            outValues.clear();
        }

        // 兜底：元信息缺失或按偏移读取未得到数据时，回退全帧解析定位变量
        MxdbResultFrame frame;
        try {
            frame = reader->readResultFrame();
        } catch (const std::exception& e) {
            qWarning() << "mIMxdbFile1::readVariableValuesHelper: readResultFrame exception:" << e.what();
            return false;
        }
        const MxdbReader::MxdbVariable* matchedVar = nullptr;
        for (const auto& v : frame.variables) {
            // 定长名字段比对规范化：经典格式名字域空格右填充（reader 只截 \0 不去
            // 空格），帧表登记名已 trim——双侧 trimmed 再比，否则空间填充语料失配
            if (QString::fromStdString(v.name).trimmed() == varInfo.varName.trimmed()) {
                matchedVar = &v;
                break;
            }
        }

        if (!matchedVar) {
            qWarning() << "[readVariableValuesHelper] variable not found in frame:" << varInfo.varName;
            return false;
        }

        try {
            outValues = reader->readVariableValues(*matchedVar, entityIds);
        } catch (const std::exception& e) {
            // 损坏文件可抛 bad_alloc 等（垃圾 entityCount 触发超大分配）；判损坏报错而非让按需读取崩溃
            qWarning() << "mIMxdbFile1::readVariableValuesHelper: readVariableValues fallback exception:" << e.what();
            reportCorruptFileReadMessage(
                QString("变量%1数值段读取异常（%2），文件可能已损坏！").arg(varInfo.varName).arg(e.what()),
                QString("Variable %1 value block read exception (%2); the file may be corrupted!").arg(varInfo.varName).arg(e.what()));
            return false;
        }
        return true;
    }

    namespace
    {
        // X1 1d-B：V2CellType → 每节点分量数（单元-节点面值区步进）。等价旧链
        // elementTypeToComVarCount（按主类型：梁/杆/壳=6、三维实体=3）。V2CellType
        // 与旧 ElementType 的对应经 MxProjector meshCellProfile 同源（PSB 映射表）。
        // 已知微差（离散族 0D 不承载角点值区，无消费面）：Vertex 记 0（旧链
        // DP3D 记 3）、Line 记 6（旧链 Gap 记 0）。
        int v2CellTypeToComVarCount(postbridge::V2CellType type)
        {
            using T = postbridge::V2CellType;
            switch (type)
            {
            case T::Line:                    // 梁/杆（Line2/Line3）
                return 6;
            case T::Triangle:                // 壳 Tri3 / Rigid 三角（杆族同 6）
            case T::Quad:                    // 壳 Quad4 / CY_ 占位
            case T::QuadraticTriangle:
            case T::QuadraticQuad:
                return 6;
            case T::Tetra:
            case T::QuadraticTetra:
            case T::Pyramid:
            case T::QuadraticPyramid:
            case T::Wedge:
            case T::QuadraticWedge:
            case T::Hexahedron:
            case T::QuadraticHexahedron:     // 三维实体族
                return 3;
            default:                         // Vertex（0D 离散）/Invalid
                return 0;
            }
        }

        // rid → (每节点分量数, 节点连续 id 列表)——自 q 部件单元行表装配（等价
        // 旧 db getEleTypeByEleId/getNodeIdsByEleId 消费面；节点数=行实际宽度）
        std::map<int, std::pair<int, std::vector<int>>> buildElementInfoTable(
            const std::shared_ptr<postbridge::PostCorpusQuery>& query, int frame)
        {
            std::map<int, std::pair<int, std::vector<int>>> table;
            if (!query || !query->valid())
                return table;
            for (int partId : query->parts(frame))
            {
                for (const auto& row : query->part(frame, partId).elements())
                {
                    table.emplace(row.rid,
                        std::make_pair(v2CellTypeToComVarCount(row.type), row.nodes));
                }
            }
            return table;
        }
    }

    bool mIMxdbFile1::readElementNodeFaceValuesHelper(
        const QString& frameFile,
        const MxFrameVarInfo& varInfo,
        const std::shared_ptr<postbridge::PostCorpusQuery>& corpusQuery,
        int frame,
        const std::vector<int>& elementIds,
        std::vector<MxdbReader::MxdbElementNodeFaceValue>& outValues)
    {
        if (!corpusQuery || !corpusQuery->valid())
            return false;

        MxdbReaderBase* reader = ensureFrameReader(frameFile);
        if (reader == nullptr) {
            return false;
        }

        // 单元信息表按帧一次装配，供值区 reader 逐单元取“每节点分量数+节点表”
        //（mxdb 值区不存节点号——同旧实现注）
        const auto elemInfo = buildElementInfoTable(corpusQuery, frame);

        MxdbReader::MxdbVariable var = convertToMxdbVariable(varInfo);
        auto elementInfoProvider = [&elemInfo](int elementId) {
            MxdbReader::MxdbElementNodeFaceInfo info;
            auto it = elemInfo.find(elementId);
            if (it != elemInfo.end())
            {
                info.comVarCount = it->second.first;
                info.nodeCount = static_cast<int>(it->second.second.size());
                info.nodeIds = it->second.second;
            }
            return info;
            };
        try {
            outValues = reader->readElementNodeFaceValues(var, elementInfoProvider, elementIds);
        } catch (const std::exception& e) {
            qWarning() << "mIMxdbFile1::readElementNodeFaceValuesHelper: readElementNodeFaceValues exception:" << e.what();
            reportCorruptFileReadMessage(
                QString("变量%1单元节点面数值段读取异常（%2），文件可能已损坏！").arg(varInfo.varName).arg(e.what()),
                QString("Variable %1 element-node-face value block read exception (%2); the file may be corrupted!").arg(varInfo.varName).arg(e.what()));
            return false;
        }
        return true;
    }

    void mIMxdbFile1::slot_importAllMxDbFile()
    {
        mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(true);

        // D 阶段（2026-11-11）旧链退役：导入恒走新链（桥翻译+搬运层），
        // 开关（MXPOST_SOURCE）与影子对账会话随旧链下课，历史产物见战役档案。
        MxNewChainSession newChainSession;

        QFileInfo inifinfo(_initFileName);
        QString inifname = inifinfo.completeBaseName();
        if (inifname.isEmpty())
            inifname = inifinfo.dir().dirName();
        _postDataName = inifname;
        bool openinit = this->openFileStatus(_initFileName);
        if (openinit)
        {
            // 产品线交给新链会话（探测在 openFileStatus 内完成并落在 _productLine）。
            // 显式文件的值区单精度且分量布局与隐式不同，值层（PostCorpus 惰性
            // 取值）必须用显式读器重开帧文件才能取到正确的值
            {
                MxdbReader::MxdbProductLine line = MxdbReader::MxdbProductLine::Implicit;
                if (_productLine == 1)
                    line = MxdbReader::MxdbProductLine::Explicit;
                else if (_productLine == 2)
                    line = MxdbReader::MxdbProductLine::Motor;
                newChainSession.setProductLine(line);
            }
            bool flag = this->readInitModelDatas(&newChainSession);
            if (flag == false)
            {
                if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
                {
                    mGlobalSignals::getInstance()->outputMessageSig(2, QString("初始构型文件%1读取失败，导入中止！").arg(_initFileName), true);
                }
                else
                {
                    mGlobalSignals::getInstance()->outputMessageSig(2, QString("Failed to read initial configuration file %1, import aborted!").arg(_initFileName), true);
                }
                mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(false);
                return;
            }
            emit readFileSuccessSig(_initFileName);
        }
        else
        {
            if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
            {
                mGlobalSignals::getInstance()->outputMessageSig(2, QString("没有初始帧文件..."), true);
            }
            else
            {
                MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, tr("No initial frame file available..."));
            }
            mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(false);
            return;
        }

        //读取帧文件
        //读取后面的mxdb文件
        const int nframe = _frameFiles.size();

        ////对文件进行分类
        QString str = "";
        QHash<QString, QVector<QString>> names{};
        for (int fi = 0; fi < nframe; ++fi)
        {
            QString framefile = _frameFiles.at(fi);
            QStringList lis = framefile.split('/');
            QString fileName = lis[lis.size() - 1];
            fileName.remove(".mxdb");
            int index = fileName.lastIndexOf('_');
            QString temp = fileName.mid(0, index);
            if (names.constFind(temp) != names.cend())
            {
                names[temp].push_back(framefile);
            }
            else
            {
                QVector<QString> vec{ framefile };
                names.insert(temp, vec);
            }
        }

        //给文件排序
        QMap<QDateTime, QVector<QString>> fileMap{};
        for (auto vec : names)
        {
            QString fileName = *(vec.begin());
            QFileInfo info(fileName);
            QDateTime time = info.lastModified();
            fileMap.insert(time, vec);
        }
        QList<QString> fileNames{};
        //按时间排序
        fileNames.reserve(nframe);
        for (auto it : fileMap)
        {
            QMap<double, QString> temp{};
            for (int i = 0; i < it.size(); ++i)
            {
                QString fileName = it.at(i);
                bool isopen = this->openFileStatus(fileName);
                if (!isopen)
                {
                    continue;
                }

                std::ifstream fs;
                fs.open(fileName.toLocal8Bit(), ios::in | ios::binary);
                if (!fs)
                {
                    continue;
                }

                //跳过版本号
                int v = 0;
                fs.read((char*)&v, sizeof(int));

                //读取工况名
                char caseName[64];
                fs.read(caseName, 64 * sizeof(char));

                //读取时间/频率类型，仅在0xA1B1C103及其之后的版本中
                if (_version >= 0xA1B1C103)
                {
                    int typeval;
                    fs.read((char*)&typeval, sizeof(int));
                }

                //读取并存储时间/频率
                double timeval;
                fs.read((char*)&timeval, sizeof(double));
                temp.insert(timeval, fileName);
            }
            if (temp.size() < it.size())
            {
                for (int i = 0; i < it.size(); ++i)
                {
                    fileNames.append(it.at(i));
                }
            }
            else
            {
                for (auto tep : temp)
                {
                    fileNames.append(tep);
                }
            }
        }

        bool isFirst = false;
        for (int fi = 0; fi < nframe; ++fi)
        {
            QString framefile = fileNames.at(fi);

            std::ifstream fs;
            std::unique_ptr<MxdbReaderBase> reader = createMxdbReader(fs, _version);

            if (!reader->open(framefile.toStdWString()))
            {
                emit readMxdbErrorSig(FileNotOpen);
                continue;
            }


            MxdbResultFrame frame;
            try {
                frame = reader->readResultFrame();
            } catch (const std::exception& e) {
                // 损坏文件可抛 bad_alloc 等（如垃圾数量字段触发超大 resize），
                // 跳过该帧而非让导入线程崩溃
                qWarning() << "mIMxdbFile1: result frame" << (fi + 1) << "read exception:" << e.what();
                if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
                {
                    mGlobalSignals::getInstance()->outputMessageSig(2, QString("结果帧%1读取异常（%2），该帧已跳过，文件可能已损坏！").arg(fi + 1).arg(e.what()), true);
                }
                else
                {
                    mGlobalSignals::getInstance()->outputMessageSig(2, QString("Result frame %1 read exception (%2), frame skipped; the file may be corrupted!").arg(fi + 1).arg(e.what()), true);
                }
                emit readMxdbErrorSig(UnknownError);
                continue;
            }
            // 新链（D 阶段起唯一链路）：帧元数据翻译+V2 语料积累（X1 1d-C 起
            // session-only，不投影 db；失败=通用失败文案+跳帧）
            bool ok = newChainSession.projectResult(frame, framefile, fi + 1);

            if (!ok)
            {
                // S6 帧装载回归诊断（2026-11-09）：失败仅发 sig+continue，帧静默丢失，
                // 切帧时 GUI 死等"帧 N 装载中"。补帧号透出，使导入期丢帧可观测
                qWarning() << "mIMxdbFile1: result frame" << (fi + 1) << "build failed, skipped:"
                           << QString::fromStdString(frame.caseName);
                if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
                {
                    mGlobalSignals::getInstance()->outputMessageSig(2, QString("结果帧%1构建失败，该帧已跳过（详见输出信息与调试日志）！").arg(fi + 1), true);
                }
                else
                {
                    mGlobalSignals::getInstance()->outputMessageSig(2, QString("Result frame %1 build failed, frame skipped (see output window and debug log)!").arg(fi + 1), true);
                }
                emit readMxdbErrorSig(UnknownError);
                continue;
            }

            // X1 1d-C：db 帧登记段（getModelData/帧名帧文件覆写/appendModelData）
            // 随 session-only 化删除——帧元数据由帧表登记处按名供给。

            if (frame.sameFrame == 0)
            {
                if (!isFirst)
                {
                    _flag.insert(fi + 1, -1);
                    isFirst = true;
                }
                else
                {
                    _flag.insert(fi + 1, 0);
                }
            }
            else
            {
                _flag.insert(fi + 1, frame.sameFrame);
            }

            int endtag = frame.endTag;
            if (endtag == 0xA1B1C1D2)
            {
                emit readFileSuccessSig(framefile);
            }
            continue;
        }

        mGlobalSignals::getInstance()->setProgressBarValue(90);
        // X1 1d-C：db freeInitframe/ParseMesh 网格面解析段随 session-only 化删除
        //（产物只服务旧桥渲染的 db 网格面缓存；V2 面拓扑由渲染侧自算）。

        // T1a（P4-b 稳定组）会话登记恒化：桥会话（postbridge::PostCorpus，导入
        // 语料的终态数据源）改为恒构建、恒登记，不再看 MXR_POST_BRIDGE 开关。
        // 原因：后续面板批都经 findPostCorpusQuery(QString()) 领查询句柄 q，若只在
        // v2 开关下登记，缺省环境（无 MXR_POST_BRIDGE）的登记表是空的，面板批
        // 恒领到空 q，缺省环境下面板无法工作。构造本身廉价（把导入期已积累的
        // 逐帧翻译件登记成会话），old 渲染也不消费它。本处只管入册；分派面的
        // 现状（T3b 后）：值选择登记（registerPostBridgeValueSelection）已由
        // T3b 摘掉 env 门同样恒化——只要会话在册就登记，缺省环境 q.value()
        // 才非空（因果与分层见 mPostBridgeAttach.h/.cpp 注释）；仍按
        // MXR_POST_BRIDGE 开关走的只剩两处——渲染装载分派（attachPostModelDispatch）
        // 与派生工况镜像接线（postBridgeCorpusOf——引擎物化派生工况时镜像登记
        // 进 corpus 的取会话口，活跃组迁移前再议是否恒化）。会话非空的前提是
        // 新链导入已产出初始模型（makeBridgeSessionOpaque 内部判 model0）；
        // 构建失败=无登记（fail-soft 不变）。
        std::shared_ptr<void> bridgeSession = newChainSession.makeBridgeSessionOpaque();
        if (bridgeSession)
            MIOFile::storePostBridgeSession(_initFileName, _postDataName, std::move(bridgeSession)); // X1 1d-C：名键自推（file=初始帧路径，name=completeBaseName 口径同旧调用侧建库规则）
        // X1 1d-B：帧表随会话一并登记（懒读器元数据源——read* 族按名领取
        // 帧文件/变量信息，db 退役后的替身）
        {
            QVector<MxFrameEntryInfo> frameTable;
            newChainSession.exportFrameTable(frameTable);
            MIOFile::storePostFrameTable(_initFileName, _postDataName, std::move(frameTable));
        }
        // X1 1d-C：集合四桶随导入完成侧直投（旧投影层 buildSets 的 GUI 侧
        // 对应物，集合数据流不再经过 db；partSets 恒空=与旧 db 侧逐位等价）
        MIOFile::storePostSetStore(_initFileName, _postDataName, newChainSession.makeSetStore());

        mGlobalSignals::getInstance()->setProgressBarValue(95);

        emit finishedImportAllMxDbFileSig();

        mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(false);
    }


    bool mIMxdbFile1::readCloudData(const QString& pname, int f, const QString& var, const QString& compo, const QString& layer, const QString& complex, const QString& global, QVector<double> local, bool isexport, bool useCornerData, bool trackCoord, const QList<int>& trackNodeIds, bool planish)
    {
        Q_UNUSED(local);
        Q_UNUSED(isexport);
        // X1 1d-B：本重载的读值只写 db（旧桥渲染消费），v2 无消费——按收口批
        // 既定口径收缩为登记-only：查帧表验变量在场，登记 V2 值层的查询条件
        //（值装载由 MxValueSource 按登记直读文件），不再写任何 db 容器。
        // P3：global（坐标系名）随登记透传——"Global"/空=不旋转；用户系名由
        // 登记层按活跃定义携带内联几何（值层旋转/柱球逐节点基）。
        // useCornerData（2026-11-21 云图"使用角点数据"）：登记携带角点态，值层
        // 装载换双层口（GUI 门控保证仅 Stress(N)/Strain(N) 置位）
        // trackCoord（2026-11-21 云图"使用跟踪坐标"）：登记携带跟踪态+拟合
        // 锚点集，值层逐帧 Kabsch 刚体拟合覆写随动系（GUI 门控保证仅自定义
        // 直角系置位）
        // planish（2026-11-25 云图"简单磨平"）：登记携带磨平态，值层把单元域值
        // 平均到节点并按节点域报
        MxFrameEntryInfo entry;
        if (!findPostFrameEntry(pname, f, entry))
            return false;
        const int nvar = entry.vars.size();
        for (int i = 0; i < nvar; ++i)
        {
            const MxFrameVarInfo& varinfo = entry.vars.at(i);
            if (varinfo.varName == var)
            {
                registerPostBridgeValueSelection(pname, f, var, compo, layer, complex,
                    varinfo.varType, global, useCornerData, trackCoord, trackNodeIds, planish);
                // c5 失效触发（G1 修复轮 1 起挂本活重载——显示/回看/动画/派生
                // 引擎源帧读主链）：换变量重登记后失效渲染侧 V2 帧代理值缓存，
                // 实现注见 mPostBridgeAttach.cpp
                invalidatePostRenderValueCaches(pname, f);
                return true;
            }
        }
        return false;
    }

    bool mIMxdbFile1::readResultData(const QString& pname, int f, const QString& var, const QStringList& compos, const QString& layer, const QString& complex, const QString& global, QVector<double> local, std::set<int>& ids, QHash<QString, QHash<int, double>>& allVals, int& flag)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——帧文件+变量信息自导入
        // 会话来；节点域换算走 q（nodeidmap 等价）
        MxFrameEntryInfo entry;
        if (!findPostFrameEntry(pname, f, entry))
            return false;
        const auto corpusQuery = findPostCorpusQuery(pname);
        //获取局部坐标系
        //坐标系
        QVector<double> coordinate = {
            1,0,0,
            0,1,0,
            0,0,1
        };
        if (global == QString("Global"))
        {
            coordinate = {
                1,0,0,
                0,1,0,
                0,0,1
            };

        }
        else if (global == "")
        {
            coordinate = {
                1,0,0,
                0,1,0,
                0,0,1
            };

        }
        else
        {
            coordinate.clear(); // 旧 db getAllcoordinate 恒返空实现，按空复刻
        }

        QVector<double> userCoord = local;


        const int nvar = entry.vars.size();
        for (int i = 0; i < nvar; ++i)
        {
            const MxFrameVarInfo& varinfo = entry.vars.at(i);
            if (varinfo.varName == var)
            {
                //打开文件
                bool isopen = openFileStatus(entry.file);
                if (!isopen)
                    return false;

                //获取分量数
                const int ncompo = varinfo.nCompo;

                //存储ID值
                int maxID = 0, minID = 0;

                flag = varinfo.varType;

                std::vector<MxdbReader::MxdbVariableValue> values;
                if (!readVariableValuesHelper(entry.file, varinfo, {}, values))
                    return false;

                //获取当前变量中的变量分量个数
                const int nresult = varinfo.varCount;
                for (const auto& val : values)
                {
                    int id = val.entityId;

                    if (ids.count(id) <= 0)
                        continue;

                    int offset = 0;
                    for (int k = 0; k < nresult; ++k)
                    {
                        //获取层数及层索引
                        const int nlayer = varinfo.varLayer.at(k);
                        const int layerindex = varinfo.varLayerNames1.at(k).indexOf(layer);

                        //计算分量值个数
                        int nval;
                        if (nlayer == 0)
                        {
                            if (ncompo == 0)
                                nval = 1;
                            else
                                nval = ncompo;
                        }
                        else
                        {
                            if (ncompo == 0)
                                nval = nlayer;
                            else
                                nval = ncompo * nlayer;
                        }

                        if (offset + nval > static_cast<int>(val.realValues.size()))
                        {
                            offset += nval;
                            continue;
                        }

                        //值（实部/虚部）
                        double* realVals = new double[nval];
                        double* imagVals = new double[nval];
                        for (int i = 0; i < nval; i++)
                        {
                            realVals[i] = val.realValues[offset + i];
                            imagVals[i] = val.imagValues[offset + i];
                        }

                        for (auto compo : compos)
                        {
                            QVector<double> dis;
                            for (int i = 0; i < nval; i++)
                                dis.push_back(realVals[i]);

                            // 使用局部可修改副本进行坐标转换
                            double* val = new double[nval];
                            double* val1 = new double[nval];
                            for (int i = 0; i < nval; i++)
                            {
                                val[i] = realVals[i];
                                val1[i] = imagVals[i];
                            }

                            if (var == QString("Displacement"))
                            {
                                QVector<double> res = multiplyMatrixVector(coordinate, dis);
                                delete[]val;
                                val = new double[res.size()];
                                std::copy(res.constBegin(), res.constEnd(), val);
                            }

                            //场变量局部柱坐标系转化
                            if (userCoord.size() > 0 && (compo == "X" || compo == "Y" || compo == "Z" ||
                                compo == "XX" || compo == "YY" || compo == "ZZ" || compo == "XY" ||
                                compo == "YZ" || compo == "XZ"))
                            {
                                QVector3D oldVec;
                                oldVec.setX(dis[0]);
                                oldVec.setY(dis[1]);
                                oldVec.setZ(dis[2]);

                                if (userCoord.size() % 3 != 0) return false;
                                QVector<QVector3D> vector3Ds;
                                int numVectors = userCoord.size() / 3;
                                for (int i = 0; i < numVectors; ++i)
                                {
                                    int index = i * 3;
                                    double x = userCoord[index];
                                    double y = userCoord[index + 1];
                                    double z = userCoord[index + 2];
                                    vector3Ds.append(QVector3D(x, y, z));
                                }

                                QVector3D newVec = transVector(oldVec, vector3Ds[0], vector3Ds[1], vector3Ds[2]);

                                if (var == QString("Displacement"))
                                {
                                    dis[0] = newVec[0];
                                    dis[1] = newVec[1];
                                    dis[2] = newVec[2];

                                    delete[]val;
                                    val = new double[dis.size()];
                                    std::copy(dis.constBegin(), dis.constEnd(), val);
                                }
                                else if (var == QString("Stress(N)"))
                                {
                                    dis[0] = newVec[0];
                                    dis[1] = newVec[1];
                                    dis[2] = newVec[2];

                                    dis[3] = sqrt(dis[1] * dis[1] + dis[2] * dis[2]);
                                    dis[4] = sqrt(dis[0] * dis[0] + dis[2] * dis[2]);
                                    dis[5] = sqrt(dis[0] * dis[0] + dis[1] * dis[1]);

                                    delete[]val;
                                    val = new double[dis.size()];
                                    std::copy(dis.constBegin(), dis.constEnd(), val);
                                }
                            }
                            //获取当前分量的索引
                            const int compoi = varinfo.compoNames.indexOf(compo);

                            //计算分量的索引
                            int valindex;
                            if (nlayer == 0)
                            {
                                if (ncompo == 0)
                                    valindex = 0;
                                else
                                    valindex = compoi;
                            }
                            else
                            {
                                if (ncompo == 0)
                                    valindex = layerindex + compoi;
                                else
                                    valindex = ncompo * layerindex + compoi;
                            }

                            double tempval;

                            if ((complex == QString("实部") || complex == QString("Real")) && compo != QString("Mag"))
                            {
                                tempval = val[valindex];
                            }
                            else if ((complex == QString("虚部") || complex == QString("Img")) && compo != QString("Mag"))
                            {
                                tempval = val1[valindex];
                            }
                            else if ((complex == QString("幅值") || complex == QString("Amplitude")) && compo != QString("Mag"))
                            {
                                double v0 = val[valindex];
                                double v1 = val1[valindex];
                                tempval = sqrt(v0 * v0 + v1 * v1);
                            }
                            else if ((complex == QString("相位") || complex == QString("Phase")) && compo != QString("Mag"))
                            {
                                // 实部
                                double v0 = val[valindex];
                                // 虚部
                                double v1 = val1[valindex];
                                tempval = atan(v1 / v0) * 180 / 3.1415926 + 180;
                                //cout <<"id = "<< id <<"\t"<< "real:v0 = " << v0 << "\t" << "imag:v1 = " << v1 << "\t" << "tempval = " << tempval << "\t" << "\n";
                            }
                            else
                            {
                                // 这里计算mag合量值
                                if (valindex == -1 && nval == 3 && compo == "Mag")
                                {
                                    tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2] +
                                        val1[0] * val1[0] + val1[1] * val1[1] + val1[2] * val1[2]);
                                }
                                else if (valindex == -1 && nval == 3 && compo == "Mag cos(wt+phase)")
                                {
                                    tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2]);
                                }
                                else
                                    tempval = val[valindex];
                            }

                            QHash<int, double> curVals = allVals.value(compo);
                            //防止输出无关的节点的值
                            if (varinfo.varType == 0)
                            {
                                if (corpusQuery->node(id).continuousId() >= 0)
                                {
                                    curVals.insert(id, tempval);
                                }
                            }
                            else
                            {
                                curVals.insert(id, tempval);
                            }
                            allVals.insert(compo, curVals);

                            delete[]val;
                            delete[]val1;
                        }
                        delete[]realVals;
                        delete[]imagVals;
                        offset += nval;
                    }
                }
                return true;
            }
        }
        return false;
    }

    bool mIMxdbFile1::readResultData(const QString& pname, int f, const QString& var, const QStringList& compos, const QString& layer, const QString& complex, const QString& global, QVector<double> local, QHash<QString, QHash<int, double>>& allVals, int& flag)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——帧文件+变量信息自导入
        // 会话来；节点域换算走 q（nodeidmap 等价）
        MxFrameEntryInfo entry;
        if (!findPostFrameEntry(pname, f, entry))
            return false;
        const auto corpusQuery = findPostCorpusQuery(pname);
        //获取局部坐标系
        //坐标系
        QVector<double> coordinate = {
            1,0,0,
            0,1,0,
            0,0,1
        };
        if (global == QString("Global"))
        {
            coordinate = {
                1,0,0,
                0,1,0,
                0,0,1
            };

        }
        else if (global == "")
        {
            coordinate = {
                1,0,0,
                0,1,0,
                0,0,1
            };

        }
        else
        {
            coordinate.clear(); // 旧 db getAllcoordinate 恒返空实现，按空复刻
        }

        QVector<double> userCoord = local;


        const int nvar = entry.vars.size();
        for (int i = 0; i < nvar; ++i)
        {
            const MxFrameVarInfo& varinfo = entry.vars.at(i);
            if (varinfo.varName == var)
            {
                //打开文件
                bool isopen = openFileStatus(entry.file);
                if (!isopen)
                    return false;

                //获取分量数
                const int ncompo = varinfo.nCompo;

                //存储ID值
                int maxID = 0, minID = 0;

                flag = varinfo.varType;
                QHash<int, double> curVals{};

                std::vector<MxdbReader::MxdbVariableValue> values;
                if (!readVariableValuesHelper(entry.file, varinfo, {}, values))
                    return false;

                //获取当前变量中的变量分量个数
                const int nresult = varinfo.varCount;
                for (const auto& val : values)
                {
                    int id = val.entityId;

                    int offset = 0;
                    for (int k = 0; k < nresult; ++k)
                    {
                        //获取层数及层索引
                        const int nlayer = varinfo.varLayer.at(k);
                        const int layerindex = varinfo.varLayerNames1.at(k).indexOf(layer);

                        //计算分量值个数
                        int nval;
                        if (nlayer == 0)
                        {
                            if (ncompo == 0)
                                nval = 1;
                            else
                                nval = ncompo;
                        }
                        else
                        {
                            if (ncompo == 0)
                                nval = nlayer;
                            else
                                nval = ncompo * nlayer;
                        }

                        if (offset + nval > static_cast<int>(val.realValues.size()))
                        {
                            offset += nval;
                            continue;
                        }

                        //值（实部/虚部）
                        double* realVals = new double[nval];
                        double* imagVals = new double[nval];
                        for (int i = 0; i < nval; i++)
                        {
                            realVals[i] = val.realValues[offset + i];
                            imagVals[i] = val.imagValues[offset + i];
                        }

                        for (auto compo : compos)
                        {
                            QVector<double> dis;
                            for (int i = 0; i < nval; i++)
                                dis.push_back(realVals[i]);

                            // 使用局部可修改副本
                            double* val = new double[nval];
                            double* val1 = new double[nval];
                            for (int i = 0; i < nval; i++)
                            {
                                val[i] = realVals[i];
                                val1[i] = imagVals[i];
                            }

                            if (var == QString("Displacement"))
                            {
                                QVector<double> res = multiplyMatrixVector(coordinate, dis);
                                delete[]val;
                                val = new double[res.size()];
                                std::copy(res.constBegin(), res.constEnd(), val);
                            }

                            //场变量局部柱坐标系转化
                            if (userCoord.size() > 0 && (compo == "X" || compo == "Y" || compo == "Z" ||
                                compo == "XX" || compo == "YY" || compo == "ZZ" || compo == "XY" ||
                                compo == "YZ" || compo == "XZ"))
                            {
                                QVector3D oldVec;
                                oldVec.setX(dis[0]);
                                oldVec.setY(dis[1]);
                                oldVec.setZ(dis[2]);

                                if (userCoord.size() % 3 != 0) return false;
                                QVector<QVector3D> vector3Ds;
                                int numVectors = userCoord.size() / 3;
                                for (int i = 0; i < numVectors; ++i)
                                {
                                    int index = i * 3;
                                    double x = userCoord[index];
                                    double y = userCoord[index + 1];
                                    double z = userCoord[index + 2];
                                    vector3Ds.append(QVector3D(x, y, z));
                                }

                                QVector3D newVec = transVector(oldVec, vector3Ds[0], vector3Ds[1], vector3Ds[2]);

                                if (var == QString("Displacement"))
                                {
                                    dis[0] = newVec[0];
                                    dis[1] = newVec[1];
                                    dis[2] = newVec[2];

                                    delete[]val;
                                    val = new double[dis.size()];
                                    std::copy(dis.constBegin(), dis.constEnd(), val);
                                }
                                else if (var == QString("Stress(N)"))
                                {
                                    dis[0] = newVec[0];
                                    dis[1] = newVec[1];
                                    dis[2] = newVec[2];

                                    dis[3] = sqrt(dis[1] * dis[1] + dis[2] * dis[2]);
                                    dis[4] = sqrt(dis[0] * dis[0] + dis[2] * dis[2]);
                                    dis[5] = sqrt(dis[0] * dis[0] + dis[1] * dis[1]);

                                    delete[]val;
                                    val = new double[dis.size()];
                                    std::copy(dis.constBegin(), dis.constEnd(), val);
                                }
                            }
                            //获取当前分量的索引
                            const int compoi = varinfo.compoNames.indexOf(compo);

                            //计算分量的索引
                            int valindex;
                            if (nlayer == 0)
                            {
                                if (ncompo == 0)
                                    valindex = 0;
                                else
                                    valindex = compoi;
                            }
                            else
                            {
                                if (ncompo == 0)
                                    valindex = layerindex + compoi;
                                else
                                    valindex = ncompo * layerindex + compoi;
                            }

                            double tempval;

                            if ((complex == QString("实部") || complex == QString("Real")) && compo != QString("Mag"))
                            {
                                tempval = val[valindex];
                            }
                            else if ((complex == QString("虚部") || complex == QString("Img")) && compo != QString("Mag"))
                            {
                                tempval = val1[valindex];
                            }
                            else if ((complex == QString("幅值") || complex == QString("Amplitude")) && compo != QString("Mag"))
                            {
                                double v0 = val[valindex];
                                double v1 = val1[valindex];
                                tempval = sqrt(v0 * v0 + v1 * v1);
                            }
                            else if ((complex == QString("相位") || complex == QString("Phase")) && compo != QString("Mag"))
                            {
                                // 实部
                                double v0 = val[valindex];
                                // 虚部
                                double v1 = val1[valindex];
                                tempval = atan(v1 / v0) * 180 / 3.1415926 + 180;
                                //cout <<"id = "<< id <<"\t"<< "real:v0 = " << v0 << "\t" << "imag:v1 = " << v1 << "\t" << "tempval = " << tempval << "\t" << "\n";
                            }
                            else
                            {
                                // 这里计算mag合量值
                                if (valindex == -1 && nval == 3 && compo == "Mag")
                                {
                                    tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2] +
                                        val1[0] * val1[0] + val1[1] * val1[1] + val1[2] * val1[2]);
                                }
                                else if (valindex == -1 && nval == 3 && compo == "Mag cos(wt+phase)")
                                {
                                    tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2]);
                                }
                                else
                                    tempval = val[valindex];
                            }
                            //防止输出无关的节点的值
                            if (varinfo.varType == 0)
                            {
                                if (corpusQuery->node(id).continuousId() >= 0)
                                {
                                    curVals.insert(id, tempval);
                                }
                            }
                            else
                            {
                                curVals.insert(id, tempval);
                            }

                            delete[]val;
                            delete[]val1;
                        }
                        delete[]realVals;
                        delete[]imagVals;
                        offset += nval;
                    }
                }
                allVals[compos[0]] = curVals;
                return true;
            }
        }
        return false;
    }

    bool mIMxdbFile1::readCloudData(const QString& pname, int f, const QString& var, const QString& compo, const QString& layer, const QString& complex, const QString& global, QVector<double> local, Compones& componeData, bool isexport)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——帧文件+变量信息自导入
        // 会话来；节点域换算走 q（nodeidmap 等价）
        MxFrameEntryInfo entry;
        if (!findPostFrameEntry(pname, f, entry))
            return false;
        const auto corpusQuery = findPostCorpusQuery(pname);
        //获取局部坐标系
        //坐标系
        QVector<double> coordinate = {
            1,0,0,
            0,1,0,
            0,0,1
        };
        if (global == QString("Global"))
        {
            coordinate = {
                1,0,0,
                0,1,0,
                0,0,1
            };

        }
        else if (global == "")
        {
            coordinate = {
                1,0,0,
                0,1,0,
                0,0,1
            };

        }
        else
        {
            coordinate.clear(); // 旧 db getAllcoordinate 恒返空实现，按空复刻
        }

        QVector<double> userCoord = local;


        componeData.isD = true;
        componeData.frameID = f;

        const int nvar = entry.vars.size();
        for (int i = 0; i < nvar; ++i)
        {
            const MxFrameVarInfo& varinfo = entry.vars.at(i);
            if (varinfo.varName == var)
            {
                //打开文件
                bool isopen = openFileStatus(entry.file);
                if (!isopen)
                    return false;

                // 使用 MxdbReader 读取变量
                std::vector<MxdbReader::MxdbVariableValue> values;
                if (!readVariableValuesHelper(entry.file, varinfo, {}, values))
                    return false;

                //获取分量数
                const int ncompo = varinfo.nCompo;

                //获取当前分量的索引
                const int compoi = varinfo.compoNames.indexOf(compo);

                //存储值
                double maxval = -DBL_MAX, minval = DBL_MAX;
                //存储ID值
                int maxID = 0, minID = 0;

                componeData.flag = varinfo.varType;

                //获取当前变量中的变量分量个数
                const int nresult = varinfo.varCount;
                for (int k = 0; k < nresult; ++k)
                {
                    //获取层数及层索引
                    const int nlayer = varinfo.varLayer.at(k);

                    const int layerindex = varinfo.varLayerNames1.at(k).indexOf(layer);

                    //计算分量值个数及所需值的索引
                    int nval, valindex;
                    if (nlayer == 0)
                    {
                        if (ncompo == 0)
                        {
                            nval = 1;
                            valindex = 0;
                        }
                        else
                        {
                            nval = ncompo;
                            valindex = compoi;
                        }
                    }
                    else
                    {
                        if (ncompo == 0)
                        {
                            nval = nlayer;
                            valindex = layerindex + compoi;
                        }
                        else
                        {
                            nval = ncompo * nlayer;
                            valindex = ncompo * layerindex + compoi;
                        }
                    }

                    // 计算当前 shape 在 value 数组中的偏移
                    int offset = 0;
                    for (int kk = 0; kk < k; ++kk)
                    {
                        const int prevLayer = varinfo.varLayer.at(kk);
                        const int prevNval = (prevLayer == 0) ? (ncompo == 0 ? 1 : ncompo) : (ncompo == 0 ? prevLayer : ncompo * prevLayer);
                        offset += prevNval;
                    }

                    for (const auto& val : values)
                    {
                        int id = val.entityId;
                        int cid = -1;
                        if (varinfo.varType == 0)
                            cid = qMax(corpusQuery->node(id).continuousId(), 0); // 旧 .value(id) 缺号默认 0，同构复刻

                        if (offset + nval > static_cast<int>(val.realValues.size()))
                            continue;

                        const double* value = val.realValues.data() + offset;
                        const double* value1 = val.imagValues.data() + offset;
                        QVector<double> dis;
                        for (int i = 0; i < nval; i++)
                            dis.push_back(value[i]);

                        //场变量局部柱坐标系转化
                        if (userCoord.size() > 0 && (compo == "X" || compo == "Y" || compo == "Z" ||
                            compo == "XX" || compo == "YY" || compo == "ZZ" || compo == "XY" ||
                            compo == "YZ" || compo == "XZ"))
                        {
                            QVector3D oldVec;
                            oldVec.setX(dis[0]);
                            oldVec.setY(dis[1]);
                            oldVec.setZ(dis[2]);

                            if (userCoord.size() % 3 != 0) return false;
                            QVector<QVector3D> vector3Ds;
                            int numVectors = userCoord.size() / 3;
                            for (int i = 0; i < numVectors; ++i)
                            {
                                int index = i * 3;
                                double x = userCoord[index];
                                double y = userCoord[index + 1];
                                double z = userCoord[index + 2];
                                vector3Ds.append(QVector3D(x, y, z));
                            }

                            QVector3D newVec = transVector(oldVec, vector3Ds[0], vector3Ds[1], vector3Ds[2]);

                            if (var == QString("Displacement"))
                            {
                                dis[0] = newVec[0];
                                dis[1] = newVec[1];
                                dis[2] = newVec[2];
                            }
                            else if (var == QString("Stress(N)"))
                            {
                                dis[0] = newVec[0];
                                dis[1] = newVec[1];
                                dis[2] = newVec[2];

                                dis[3] = sqrt(dis[1] * dis[1] + dis[2] * dis[2]);
                                dis[4] = sqrt(dis[0] * dis[0] + dis[2] * dis[2]);
                                dis[5] = sqrt(dis[0] * dis[0] + dis[1] * dis[1]);
                            }
                        }

                        double tempval;
                        if (complex == QString("实部") || complex == QString("Real"))
                        {
                            tempval = value[valindex];
                        }
                        else if (complex == QString("虚部") || complex == QString("Img"))
                        {
                            tempval = value1[valindex];
                        }
                        else if (complex == QString("幅值") || complex == QString("Amplitude"))
                        {
                            double v0 = value[valindex];
                            double v1 = value1[valindex];
                            tempval = sqrt(v0 * v0 + v1 * v1);
                        }
                        else if (complex == QString("相位") || complex == QString("Phase"))
                        {
                            double v0 = value[valindex];
                            double v1 = value1[valindex];
                            tempval = atan(v1 / v0) * 180 / 3.1415926 + 180;
                        }
                        else
                        {
                            if (valindex == -1 && nval == 3 && compo == "Mag")
                            {
                                tempval = sqrt(value[0] * value[0] + value[1] * value[1] + value[2] * value[2] +
                                    value1[0] * value1[0] + value1[1] * value1[1] + value1[2] * value1[2]);
                            }
                            else if (valindex == -1 && nval == 3 && compo == "Mag cos(wt+phase)")
                            {
                                tempval = sqrt(value[0] * value[0] + value[1] * value[1] + value[2] * value[2]);
                            }
                            else
                                tempval = value[valindex];
                        }
                        if (varinfo.varType == 0)
                        {
                            componeData.value1.insert(cid, tempval);
                        }
                        else
                        {
                            componeData.value1.insert(id, tempval);
                        }

                        if (tempval > maxval)
                        {
                            maxval = tempval;
                            maxID = id;
                        }
                        if (tempval < minval)
                        {
                            minval = tempval;
                            minID = id;
                        }
                    }
                }

                /*QList<QPair<int, double>> temp{};
                temp.append(QPair<int, double>(maxID, maxval));
                temp.append(QPair<int, double>(minID, minval));*/
                componeData.varName = var;
                componeData.compoName = compo;
                //QHash<int,QVector3D> dis = outputDatabase->getDisplacementDataByFrameID(1);
                return true;
            }
        }
        return false;
    }

    // 已迁移到 MxdbReader::readElementNodeFaceValues
    bool mIMxdbFile1::readCloudData(const QString& pname, int f, const QString& var, const QString& compo, bool isexport)
    {
        Q_UNUSED(isexport);
        // X1 1d-B：原四参重载=单元面值链写 db flag==2 表（旧桥消费）；
        // mSelectInfoWindow 已换 q elementNodeAt，db 写段随旧桥退役——同口径
        // 收缩为登记-only（本重载无层/复部）。
        MxFrameEntryInfo entry;
        if (!findPostFrameEntry(pname, f, entry))
            return false;
        const int nvar = entry.vars.size();
        for (int i = 0; i < nvar; ++i)
        {
            const MxFrameVarInfo& varinfo = entry.vars.at(i);
            if (varinfo.varName == var)
            {
                registerPostBridgeValueSelection(pname, f, var, compo,
                    QString(), QString(), varinfo.varType);
                invalidatePostRenderValueCaches(pname, f);
                return true;
            }
        }
        return false;
    }

    bool mIMxdbFile1::readCloudData(const QString& pname, int f, const QString& var, const QStringList& compo, std::set<int>& ids, QHash<QString, QHash<int, double>>& allVals, int& flag)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——帧文件+变量信息自导入
        // 会话来；节点域换算走 q（nodeidmap 等价）
        MxFrameEntryInfo entry;
        if (!findPostFrameEntry(pname, f, entry))
            return false;
        const auto corpusQuery = findPostCorpusQuery(pname);


        const int nvar = entry.vars.size();
        for (int i = 0; i < nvar; ++i)
        {
            const MxFrameVarInfo& varinfo = entry.vars.at(i);
            if (varinfo.varName == var)
            {
                bool isopen = openFileStatus(entry.file);
                if (!isopen)
                    return false;

                flag = 2;

                std::vector<MxdbReader::MxdbElementNodeFaceValue> values;
                if (!readElementNodeFaceValuesHelper(entry.file, varinfo, corpusQuery, f, {}, values))
                    return false;

                for (const auto& val : values)
                {
                    const int nodeCount = static_cast<int>(val.nodeIds.size());
                    if (nodeCount == 0 || val.realValuesPerNode.empty())
                        continue;
                    const int comVarCount = static_cast<int>(val.realValuesPerNode[0].size());
                    if (comVarCount == 0)
                        continue;

                    for (const auto& comName : compo)
                    {
                        const int compoi = varinfo.compoNames.indexOf(comName);
                        QHash<int, double> values = allVals[comName];
                        for (int k = 0; k < nodeCount; ++k)
                        {
                            int internalId = val.nodeIds[k];
                            const int realId = corpusQuery->realIdOf(internalId);
                            if (ids.count(realId) <= 0)
                                continue;
                            double tempVal = (compoi + 1 > comVarCount) ? 0.0 : val.realValuesPerNode[k][compoi];
                            values[realId] = tempVal;
                        }
                        allVals[comName] = values;
                    }
                }
                return true;
            }
        }
        return false;
    }


    // 已迁移到 MxdbReader::readElementNodeFaceValues
    bool mIMxdbFile1::readCloudData(const QString& pname, int f, const QString& var, const QStringList& compo, QHash<QString, QHash<int, double>>& allVals, int& flag)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——帧文件+变量信息自导入
        // 会话来；节点域换算走 q（nodeidmap 等价）
        MxFrameEntryInfo entry;
        if (!findPostFrameEntry(pname, f, entry))
            return false;
        const auto corpusQuery = findPostCorpusQuery(pname);


        const int nvar = entry.vars.size();
        for (int i = 0; i < nvar; ++i)
        {
            const MxFrameVarInfo& varinfo = entry.vars.at(i);
            if (varinfo.varName == var)
            {
                bool isopen = openFileStatus(entry.file);
                if (!isopen)
                    return false;

                flag = 2;

                std::vector<MxdbReader::MxdbElementNodeFaceValue> values;
                if (!readElementNodeFaceValuesHelper(entry.file, varinfo, corpusQuery, f, {}, values))
                    return false;

                for (const auto& val : values)
                {
                    const int nodeCount = static_cast<int>(val.nodeIds.size());
                    if (nodeCount == 0 || val.realValuesPerNode.empty())
                        continue;
                    const int comVarCount = static_cast<int>(val.realValuesPerNode[0].size());
                    if (comVarCount == 0)
                        continue;

                    for (const auto& comName : compo)
                    {
                        const int compoi = varinfo.compoNames.indexOf(comName);
                        QHash<int, double> values = allVals[comName];
                        for (int k = 0; k < nodeCount; ++k)
                        {
                            int internalId = val.nodeIds[k];
                            const int realId = corpusQuery->realIdOf(internalId);
                            double tempVal = (compoi + 1 > comVarCount) ? 0.0 : val.realValuesPerNode[k][compoi];
                            values[realId] = tempVal;
                        }
                        allVals[comName] = values;
                    }
                }
                return true;
            }
        }
        return false;
    }

    bool mIMxdbFile1::readElementNodeCompValues(const QString& pname, int f, const QString& var, QHash<int, QHash<int, QVector<double>>>& eleNodeCompVals, const std::vector<int>& elementIds)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——帧文件+变量信息自导入
        // 会话来；节点域换算走 q（nodeidmap 等价）
        MxFrameEntryInfo entry;
        if (!findPostFrameEntry(pname, f, entry))
            return false;
        const auto corpusQuery = findPostCorpusQuery(pname);


        const int nvar = entry.vars.size();
        for (int i = 0; i < nvar; ++i)
        {
            const MxFrameVarInfo& varinfo = entry.vars.at(i);
            if (varinfo.varName != var)
                continue;

            bool isopen = openFileStatus(entry.file);
            if (!isopen)
                return false;

            std::vector<MxdbReader::MxdbElementNodeFaceValue> values;
            //elementIds非空时reader仅解码所选单元，其余单元seekg跳过（免全模型解码拷贝）
            if (!readElementNodeFaceValuesHelper(entry.file, varinfo, corpusQuery, f, elementIds, values))
                return false;

            for (const auto& val : values)
            {
                const int nodeCount = static_cast<int>(val.nodeIds.size());
                if (nodeCount == 0 || val.realValuesPerNode.empty())
                    continue;

                QHash<int, QVector<double>> nodeVals;
                for (int k = 0; k < nodeCount; ++k)
                {
                    //连续id转真实节点id（与多分量出参重载同口径）
                    const int realId = corpusQuery->realIdOf(val.nodeIds[k]);
                    nodeVals.insert(realId, QVector<double>::fromStdVector(val.realValuesPerNode[k]));
                }
                eleNodeCompVals.insert(val.elementId, nodeVals);
            }
            return true;
        }
        return false;
    }


    void mIMxdbFile1::readCurveData1(const QString& pname, const QString& var, const QStringList& compos, const QString& layer, const QString& complex,
        const QVector<int>& ids, QStringList& cnames, QVector<double>& xvalues, QHash<QString, QVector<double>>& yvalues, QString caseName)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——曲线族逐帧取
        // 文件/工况/时间/变量表
        QVector<MxFrameEntryInfo> frameTable;
        if (!findPostFrameTable(pname, frameTable))
            return;

        if (ids.isEmpty())
            return;

        QHash<int, QVector<QString>> idCurNames{};

        const int nframe = frameTable.size();
        for (int i = 0; i < nframe; ++i)
        {
            const MxFrameEntryInfo& finfo = frameTable.at(i);
            if (finfo.file.isEmpty())
                continue; // 失败/跳帧槽位（与 db 缺帧 1:1；旧链此处空指针解引用 UB，新链安全跳过）
            if (caseName.compare("All") == 0 || finfo.caseName.compare(caseName) == 0)
            {
                const int nvar = finfo.vars.size();
                for (int ii = 0; ii < nvar; ++ii)
                {
                    const MxFrameVarInfo& varinfo = finfo.vars.at(ii);
                    if (varinfo.varName == var)
                    {
                        //打开文件
                        bool isopen = openFileStatus(finfo.file);
                        if (!isopen)
                            return;

                        std::vector<int> targetIds;
                        targetIds.reserve(ids.size());
                        for (int id : ids)
                            targetIds.push_back(id);

                        std::vector<MxdbReader::MxdbVariableValue> values;
                        if (!readVariableValuesHelper(finfo.file, varinfo, targetIds, values))
                            return;

                        //获取分量数
                        const int ncompo = varinfo.nCompo;

                        //生成X数据
                        xvalues.append(finfo.frameTime);

                        //获取当前变量中的变量个数
                        const int nresult = varinfo.varCount;
                        for (int k = 0; k < nresult; ++k)
                        {
                            //获取层数及层索引
                            const int nlayer = varinfo.varLayer.at(k);
                            const int layerindex = varinfo.varLayerNames1.at(k).indexOf(layer);
                            //计算分量值个数
                            int nval;
                            if (nlayer == 0)
                            {
                                if (ncompo == 0)
                                    nval = 1;
                                else
                                    nval = ncompo;
                            }
                            else
                            {
                                if (ncompo == 0)
                                    nval = nlayer;
                                else
                                    nval = ncompo * nlayer;
                            }

                            // 计算当前 shape 在 value 数组中的偏移
                            int offset = 0;
                            for (int kk = 0; kk < k; ++kk)
                            {
                                const int prevLayer = varinfo.varLayer.at(kk);
                                const int prevNval = (prevLayer == 0) ? (ncompo == 0 ? 1 : ncompo) : (ncompo == 0 ? prevLayer : ncompo * prevLayer);
                                offset += prevNval;
                            }

                            //读取变量值
                            for (const auto& v : values)
                            {
                                if (offset + nval > static_cast<int>(v.realValues.size()))
                                    continue;

                                const int id = v.entityId;
                                const double* val = v.realValues.data() + offset;
                                const double* val1 = v.imagValues.data() + offset;

                                for (QString compo : compos)
                                {
                                    //曲线名称
                                    QString cname = QString("Time-%1_%2_%3_%4-ID%5").arg(var).arg(compo).arg(layer).arg(complex).arg(id);
                                    QVector<QString> vec = idCurNames.value(id);
                                    if (!vec.contains(cname))
                                    {
                                        vec.push_back(cname);
                                        idCurNames.insert(id, vec);
                                    }


                                    //获取当前分量的索引
                                    const int compoi = varinfo.compoNames.indexOf(compo);
                                    //计算分量的索引
                                    int valindex;
                                    if (nlayer == 0)
                                    {
                                        if (ncompo == 0)
                                            valindex = 0;
                                        else
                                            valindex = compoi;
                                    }
                                    else
                                    {
                                        if (ncompo == 0)
                                            valindex = layerindex + compoi;
                                        else
                                            valindex = ncompo * layerindex + compoi;
                                    }
                                    //取值
                                    double tempval;
                                    if (complex == QString("实部"))
                                        tempval = val[valindex];
                                    else if (complex == QString("虚部"))
                                        tempval = val1[valindex];
                                    else if (complex == QString("幅值"))
                                    {
                                        double v0 = val[valindex];
                                        double v1 = val1[valindex];
                                        tempval = sqrt(v0 * v0 + v1 * v1);
                                    }
                                    else if (complex == QString("相位"))
                                    {
                                        double v0 = val[valindex];
                                        double v1 = val1[valindex];

                                        const double PI = std::acos(-1);

                                        double phase_rad = std::atan2(v1, v0);
                                        double phase_deg = phase_rad * 180.0 / PI;
                                        phase_deg = std::fmod(phase_deg, 360.0);
                                        if (phase_deg < 0) {
                                            phase_deg += 360.0;
                                        }
                                        if (std::abs(phase_deg - 360.0) < 1e-10) {
                                            phase_deg = 0.0;
                                        }

                                        tempval = phase_deg;
                                    }
                                    else
                                    {
                                        if (valindex == -1 && nval == 3 && compo == "Mag")
                                        {
                                            tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2] +
                                                val1[0] * val1[0] + val1[1] * val1[1] + val1[2] * val1[2]);
                                        }
                                        else if (valindex == -1 && nval == 3 && compo == "Mag cos(wt+phase)")
                                        {
                                            tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2]);
                                        }
                                        else
                                        {
                                            tempval = val[valindex];
                                        }
                                    }
                                    //存储
                                    QVector<double> tempvec;
                                    if (yvalues.contains(cname))
                                        tempvec = yvalues.value(cname);
                                    tempvec.append(tempval);
                                    yvalues.insert(cname, tempvec);
                                }

                                if (compos.size() == 0)
                                {
                                    //曲线名称
                                    QString cname = QString("Time-%1_%2_%3-ID%4").arg(var).arg(layer).arg(complex).arg(id);
                                    QVector<QString> vec = idCurNames.value(id);
                                    if (!vec.contains(cname))
                                    {
                                        vec.push_back(cname);
                                        idCurNames.insert(id, vec);
                                    }

                                    /** 该变量没有分量 */
                                    //存储
                                    QVector<double> tempvec;
                                    if (yvalues.contains(cname))
                                        tempvec = yvalues.value(cname);
                                    tempvec.append(val[0]);
                                    yvalues.insert(cname, tempvec);
                                }
                            }
                        }

                        for (int id : ids)
                        {
                            QVector<QString> vec = idCurNames.value(id);
                            for (auto it : vec)
                            {
                                cnames.push_back(it);
                            }
                        }
                    }
                }
            }
        }
    }

    void mIMxdbFile1::readCurveData2(const QString& pname, const QString& var, const QStringList& compos, const QString& layer, const QString& complex, const QVector<int>& ids,
        const set<int>& frameIds, QStringList& cnames, QHash<QString, QHash<int, double>>& yvalues, QString caseName)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——曲线族逐帧取
        // 文件/工况/时间/变量表
        QVector<MxFrameEntryInfo> frameTable;
        if (!findPostFrameTable(pname, frameTable))
            return;

        if (ids.isEmpty())
            return;

        QHash<int, QVector<QString>> idCurNames{};

        const int nframe = frameTable.size();
        for (int i = 0; i < nframe; ++i)
        {
            const MxFrameEntryInfo& finfo = frameTable.at(i);
            if (finfo.file.isEmpty())
                continue; // 失败/跳帧槽位（与 db 缺帧 1:1；旧链此处空指针解引用 UB，新链安全跳过）
            if (caseName.compare("All") == 0 || finfo.caseName.compare(caseName) == 0)
            {
                if (frameIds.find(finfo.frameNum) != frameIds.end())
                {
                    const int nvar = finfo.vars.size();
                    for (int ii = 0; ii < nvar; ++ii)
                    {
                        const MxFrameVarInfo& varinfo = finfo.vars.at(ii);
                        if (varinfo.varName == var)
                        {
                            //打开文件
                            bool isopen = openFileStatus(finfo.file);
                            if (!isopen)
                                return;

                            std::vector<int> targetIds;
                            targetIds.reserve(ids.size());
                            for (int id : ids)
                                targetIds.push_back(id);

                            std::vector<MxdbReader::MxdbVariableValue> values;
                            if (!readVariableValuesHelper(finfo.file, varinfo, targetIds, values))
                                return;

                            //获取分量数
                            const int ncompo = varinfo.nCompo;

                            //获取当前变量中的变量个数
                            const int nresult = varinfo.varCount;
                            for (int k = 0; k < nresult; ++k)
                            {
                                //获取层数及层索引
                                const int nlayer = varinfo.varLayer.at(k);
                                const int layerindex = varinfo.varLayerNames1.at(k).indexOf(layer);
                                //计算分量值个数
                                int nval;
                                if (nlayer == 0)
                                {
                                    if (ncompo == 0)
                                        nval = 1;
                                    else
                                        nval = ncompo;
                                }
                                else
                                {
                                    if (ncompo == 0)
                                        nval = nlayer;
                                    else
                                        nval = ncompo * nlayer;
                                }

                                // 计算当前 shape 在 value 数组中的偏移
                                int offset = 0;
                                for (int kk = 0; kk < k; ++kk)
                                {
                                    const int prevLayer = varinfo.varLayer.at(kk);
                                    const int prevNval = (prevLayer == 0) ? (ncompo == 0 ? 1 : ncompo) : (ncompo == 0 ? prevLayer : ncompo * prevLayer);
                                    offset += prevNval;
                                }

                                //读取变量值
                                for (const auto& v : values)
                                {
                                    const int id = v.entityId;
                                    if (ids.contains(id))
                                    {
                                        if (offset + nval > static_cast<int>(v.realValues.size()))
                                            continue;

                                        const double* val = v.realValues.data() + offset;
                                        const double* val1 = v.imagValues.data() + offset;

                                        for (QString compo : compos)
                                        {
                                            //曲线名称
                                            QString cname = QString("ID-%1_%2_%3_%4-f%5").arg(var).arg(compo).arg(layer).arg(complex).arg(finfo.frameNum);
                                            QVector<QString> vec = idCurNames.value(id);
                                            if (!vec.contains(cname))
                                            {
                                                vec.push_back(cname);
                                                idCurNames.insert(id, vec);
                                            }

                                            //获取当前分量的索引
                                            const int compoi = varinfo.compoNames.indexOf(compo);
                                            //计算分量的索引
                                            int valindex;
                                            if (nlayer == 0)
                                            {
                                                if (ncompo == 0)
                                                    valindex = 0;
                                                else
                                                    valindex = compoi;
                                            }
                                            else
                                            {
                                                if (ncompo == 0)
                                                    valindex = layerindex + compoi;
                                                else
                                                    valindex = ncompo * layerindex + compoi;
                                            }
                                            //取值
                                            double tempval;
                                            if (complex == QString("实部"))
                                                tempval = val[valindex];
                                            else if (complex == QString("虚部"))
                                                tempval = val1[valindex];
                                            else if (complex == QString("幅值"))
                                            {
                                                double v0 = val[valindex];
                                                double v1 = val1[valindex];
                                                tempval = sqrt(v0 * v0 + v1 * v1);
                                            }
                                            else if (complex == QString("相位"))
                                            {
                                                double v0 = val[valindex];
                                                double v1 = val1[valindex];
                                                tempval = atan(v1 / v0) * 180 / 3.1415926 + 180;
                                            }
                                            else
                                            {
                                                if (valindex == -1 && nval == 3 && compo == "Mag")
                                                {
                                                    tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2] +
                                                        val1[0] * val1[0] + val1[1] * val1[1] + val1[2] * val1[2]);
                                                }
                                                else if (valindex == -1 && nval == 3 && compo == "Mag cos(wt+phase)")
                                                {
                                                    tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2]);
                                                }
                                                else
                                                {
                                                    tempval = val[valindex];
                                                }
                                            }
                                            //存储
                                            QHash<int, double> tempvec;
                                            if (yvalues.contains(cname))
                                                tempvec = yvalues.value(cname);
                                            tempvec.insert(id, tempval);
                                            yvalues.insert(cname, tempvec);
                                        }

                                        if (compos.size() == 0)
                                        {
                                            //曲线名称
                                            QString cname = QString("ID-%1_%2_%3-f%4").arg(id).arg(var).arg(complex).arg(finfo.frameNum);
                                            QVector<QString> vec = idCurNames.value(id);
                                            if (!vec.contains(cname))
                                            {
                                                vec.push_back(cname);
                                                idCurNames.insert(id, vec);
                                            }
                                            QHash<int, double> tempvec;
                                            if (yvalues.contains(cname))
                                                tempvec = yvalues.value(cname);
                                            tempvec.insert(id, val[0]);
                                            yvalues.insert(cname, tempvec);
                                        }
                                    }
                                }
                            }

                            for (int id : ids)
                            {
                                QVector<QString> vec = idCurNames.value(id);
                                for (auto it : vec)
                                {
                                    cnames.push_back(it);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    void mIMxdbFile1::readCurveData3(const QString& pname, const QString& varx, const QString& compox, const QString& layerx, const QString& complexx,
        const QString& vary, const QStringList& composy, const QString& layery, const QString& complexy,
        const QVector<int>& ids, QStringList& cnames, QVector<double>& xvalues, QHash<QString, QVector<double>>& yvalues, QString caseName)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——曲线族逐帧取
        // 文件/工况/时间/变量表
        QVector<MxFrameEntryInfo> frameTable;
        if (!findPostFrameTable(pname, frameTable))
            return;

        if (ids.isEmpty())
            return;

        QHash<int, QVector<QString>> idCurNames{};
        const int nframe = frameTable.size();
        for (int i = 0; i < nframe; ++i)
        {
            const MxFrameEntryInfo& finfo = frameTable.at(i);
            if (finfo.file.isEmpty())
                continue; // 失败/跳帧槽位（与 db 缺帧 1:1；旧链此处空指针解引用 UB，新链安全跳过）
            if (caseName.compare("All") == 0 || finfo.caseName.compare(caseName) == 0)
            {
                const int nvar = finfo.vars.size();
                for (int ii = 0; ii < nvar; ++ii)
                {
                    const MxFrameVarInfo& varinfo = finfo.vars.at(ii);

                    //X值
                    if (varinfo.varName == varx)
                    {
                        //打开文件
                        bool isopen = openFileStatus(finfo.file);
                        if (!isopen)
                            return;

                        std::vector<int> targetIds;
                        targetIds.reserve(ids.size());
                        for (int id : ids)
                            targetIds.push_back(id);

                        std::vector<MxdbReader::MxdbVariableValue> xvaluesData;
                        if (!readVariableValuesHelper(finfo.file, varinfo, targetIds, xvaluesData))
                            return;

                        //获取分量数
                        const int ncompo = varinfo.nCompo;

                        //获取当前变量中的变量个数
                        const int nresult = varinfo.varCount;
                        for (int k = 0; k < nresult; ++k)
                        {
                            //获取层数及层索引
                            const int nlayer = varinfo.varLayer.at(k);
                            const int layerindex = varinfo.varLayerNames1.at(k).indexOf(layerx);
                            //计算分量值个数及所需值的索引
                            int nval;
                            if (nlayer == 0)
                            {
                                if (ncompo == 0)
                                    nval = 1;
                                else
                                    nval = ncompo;
                            }
                            else
                            {
                                if (ncompo == 0)
                                    nval = nlayer;
                                else
                                    nval = ncompo * nlayer;
                            }

                            // 计算当前 shape 在 value 数组中的偏移
                            int offset = 0;
                            for (int kk = 0; kk < k; ++kk)
                            {
                                const int prevLayer = varinfo.varLayer.at(kk);
                                const int prevNval = (prevLayer == 0) ? (ncompo == 0 ? 1 : ncompo) : (ncompo == 0 ? prevLayer : ncompo * prevLayer);
                                offset += prevNval;
                            }

                            //读取变量值
                            for (const auto& v : xvaluesData)
                            {
                                const int id = v.entityId;
                                if (ids.contains(id))
                                {
                                    if (offset + nval > static_cast<int>(v.realValues.size()))
                                        continue;

                                    const double* val = v.realValues.data() + offset;
                                    const double* val1 = v.imagValues.data() + offset;

                                    //获取当前分量的索引
                                    const int compoi = varinfo.compoNames.indexOf(compox);
                                    //计算分量的索引
                                    int valindex;
                                    if (nlayer == 0)
                                    {
                                        if (ncompo == 0)
                                            valindex = 0;
                                        else
                                            valindex = compoi;
                                    }
                                    else
                                    {
                                        if (ncompo == 0)
                                            valindex = layerindex + compoi;
                                        else
                                            valindex = ncompo * layerindex + compoi;
                                    }
                                    //取值
                                    double tempval;
                                    if (complexx == QString("实部"))
                                        tempval = val[valindex];
                                    else if (complexx == QString("虚部"))
                                        tempval = val1[valindex];
                                    else if (complexx == QString("幅值"))
                                    {
                                        double v0 = val[valindex];
                                        double v1 = val1[valindex];
                                        tempval = sqrt(v0 * v0 + v1 * v1);
                                    }
                                    else if (complexx == QString("相位"))
                                    {
                                        double v0 = val[valindex];
                                        double v1 = val1[valindex];
                                        tempval = atan(v1 / v0) * 180 / 3.1415926 + 180;
                                    }
                                    else
                                    {
                                        if (valindex == -1 && nval == 3 && compox == "Mag")
                                        {
                                            tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2] +
                                                val1[0] * val1[0] + val1[1] * val1[1] + val1[2] * val1[2]);
                                        }
                                        else if (valindex == -1 && nval == 3 && compox == "Mag cos(wt+phase)")
                                        {
                                            tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2]);
                                        }
                                        else
                                        {
                                            tempval = val[valindex];
                                        }
                                    }
                                    //存储
                                    xvalues.append(tempval);
                                }
                            }
                        }
                    }

                    //Y值
                    if (varinfo.varName == vary)
                    {
                        //打开文件
                        bool isopen = openFileStatus(finfo.file);
                        if (!isopen)
                            return;

                        std::vector<int> targetIds;
                        targetIds.reserve(ids.size());
                        for (int id : ids)
                            targetIds.push_back(id);

                        std::vector<MxdbReader::MxdbVariableValue> yvaluesData;
                        if (!readVariableValuesHelper(finfo.file, varinfo, targetIds, yvaluesData))
                            return;

                        //获取分量数
                        const int ncompo = varinfo.nCompo;

                        //获取当前变量中的变量个数
                        const int nresult = varinfo.varCount;
                        for (int k = 0; k < nresult; ++k)
                        {
                            //获取层数及层索引
                            const int nlayer = varinfo.varLayer.at(k);
                            const int layerindex = varinfo.varLayerNames1.at(k).indexOf(layery);
                            //计算分量值个数及所需值的索引
                            int nval;
                            if (nlayer == 0)
                            {
                                if (ncompo == 0)
                                    nval = 1;
                                else
                                    nval = ncompo;
                            }
                            else
                            {
                                if (ncompo == 0)
                                    nval = nlayer;
                                else
                                    nval = ncompo * nlayer;
                            }

                            // 计算当前 shape 在 value 数组中的偏移
                            int offset = 0;
                            for (int kk = 0; kk < k; ++kk)
                            {
                                const int prevLayer = varinfo.varLayer.at(kk);
                                const int prevNval = (prevLayer == 0) ? (ncompo == 0 ? 1 : ncompo) : (ncompo == 0 ? prevLayer : ncompo * prevLayer);
                                offset += prevNval;
                            }

                            //读取变量值
                            for (const auto& v : yvaluesData)
                            {
                                const int id = v.entityId;
                                if (ids.contains(id))
                                {
                                    if (offset + nval > static_cast<int>(v.realValues.size()))
                                        continue;

                                    const double* val = v.realValues.data() + offset;
                                    const double* val1 = v.imagValues.data() + offset;

                                    for (QString compo : composy)
                                    {
                                        //曲线名称
                                        QString cname = QString("%1_%2_%3_%4-%5_%6_%7_%8-ID%9").arg(varx).arg(compox).arg(layerx).arg(complexx)
                                            .arg(vary).arg(compo).arg(layery).arg(complexy).arg(id);
                                        QVector<QString> vec = idCurNames.value(id);
                                        if (!vec.contains(cname))
                                        {
                                            vec.push_back(cname);
                                            idCurNames.insert(id, vec);
                                        }

                                        //获取当前分量的索引
                                        const int compoi = varinfo.compoNames.indexOf(compo);
                                        //计算分量的索引
                                        int valindex;
                                        if (nlayer == 0)
                                        {
                                            if (ncompo == 0)
                                                valindex = 0;
                                            else
                                                valindex = compoi;
                                        }
                                        else
                                        {
                                            if (ncompo == 0)
                                                valindex = layerindex + compoi;
                                            else
                                                valindex = ncompo * layerindex + compoi;
                                        }
                                        //取值
                                        double tempval;
                                        if (complexy == QString("实部"))
                                            tempval = val[valindex];
                                        else if (complexy == QString("虚部"))
                                            tempval = val1[valindex];
                                        else if (complexy == QString("幅值"))
                                        {
                                            double v0 = val[valindex];
                                            double v1 = val1[valindex];
                                            tempval = sqrt(v0 * v0 + v1 * v1);
                                        }
                                        else if (complexy == QString("相位"))
                                        {
                                            double v0 = val[valindex];
                                            double v1 = val1[valindex];
                                            tempval = atan(v1 / v0) * 180 / 3.1415926 + 180;
                                        }
                                        else
                                        {
                                            if (valindex == -1 && nval == 3 && compo == "Mag")
                                            {
                                                tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2] +
                                                    val1[0] * val1[0] + val1[1] * val1[1] + val1[2] * val1[2]);
                                            }
                                            else if (valindex == -1 && nval == 3 && compo == "Mag cos(wt+phase)")
                                            {
                                                tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2]);
                                            }
                                            else
                                            {
                                                tempval = val[valindex];
                                            }
                                        }
                                        //存储
                                        QVector<double> tempvec;
                                        if (yvalues.contains(cname))
                                            tempvec = yvalues.value(cname);
                                        tempvec.append(tempval);
                                        yvalues.insert(cname, tempvec);
                                    }
                                }
                            }
                        }

                        for (int id : ids)
                        {
                            QVector<QString> vec = idCurNames.value(id);
                            for (auto it : vec)
                            {
                                cnames.push_back(it);
                            }
                        }
                    }
                }
            }
        }
    }
    bool mIMxdbFile1::readFlattenStress(const QString& pname, int f, const QString& var, const QString& compo, const QString& layer, const QString& complex, const QString& global, QVector<double> local, bool isexport)
    {
        Q_UNUSED(compo);
        Q_UNUSED(layer);
        Q_UNUSED(complex);
        Q_UNUSED(global);
        Q_UNUSED(local);
        Q_UNUSED(isexport);
        // X1 1d-B：磨平值链（读值→按单元散布/节点单元数平均→写 db）只服务
        // 旧桥渲染，v2 无磨平口（V2 值层按登记直读不磨平——known-diff，写回族
        // 修复批处置）。收缩为查帧表验变量在场即返回：不登记新选择、不失效缓存。
        // 2026-11-23 云图读链摘除本函数（旧桥退役后"磨平显示不经 V2 值层"前提
        // 失效——存根不登记致磨平开启期间切变量/分量/层时值层滞留旧选择），登记
        // 改由 readCloudData 登记-only 链承载（mPost3DResult slot_showCloud /
        // preloadFrameValues）；本函数保留待写回族修复批接回。
        MxFrameEntryInfo entry;
        if (!findPostFrameEntry(pname, f, entry))
            return false;
        const int nvar = entry.vars.size();
        for (int i = 0; i < nvar; ++i)
        {
            if (entry.vars.at(i).varName == var)
                return true;
        }
        return false;
    }

    QVector<double> mIMxdbFile1::multiplyMatrixVector(const QVector<double>& matrix, const QVector<double>& vector)
    {
        QVector<double> result;
        if (matrix.size() != 9)
        {
            return result;
        }

        //向量不足3个分量时按0补齐，避免异常数据越界（返回值恒为3个，保持调用方约定）
        const double v0 = vector.size() > 0 ? vector[0] : 0.0;
        const double v1 = vector.size() > 1 ? vector[1] : 0.0;
        const double v2 = vector.size() > 2 ? vector[2] : 0.0;

        result.append(matrix[0] * v0 + matrix[1] * v1 + matrix[2] * v2);
        result.append(matrix[3] * v0 + matrix[4] * v1 + matrix[5] * v2);
        result.append(matrix[6] * v0 + matrix[7] * v1 + matrix[8] * v2);

        return result;
    }

    QHash<int, float> mIMxdbFile1::getRendDataValue() const
    {
        return _rendDataValue;
    }

    QHash<int, QVector3D> mIMxdbFile1::getDisRendDataValue() const
    {
        return _disDataValue;
    }

    void mIMxdbFile1::setProgressBarValue(std::streampos pos)
    {
        if (_isAI) return;
        double num = (double)pos / (double)_fileSize;
        quint64 tempNum = num * 80;
        int value = tempNum;
        mGlobalSignals::getInstance()->setProgressBarValue(value);
    }

    void mIMxdbFile1::readTimeVarCurve(const QString& pname, const QString& var, QList<CurveKey> timeCurves, const QVector<int>& ids, QStringList& cnames, QVector<double>& xvalues, QHash<QString, QVector<double>>& yvalues)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——曲线族逐帧取
        // 文件/工况/时间/变量表
        QVector<MxFrameEntryInfo> frameTable;
        if (!findPostFrameTable(pname, frameTable))
            return;

        if (ids.isEmpty())
            return;

        QHash<int, QVector<QString>> idCurNames{};

        const int nframe = frameTable.size();
        for (int i = 0; i < nframe; ++i)
        {
            const MxFrameEntryInfo& finfo = frameTable.at(i);
            if (finfo.file.isEmpty())
                continue; // 失败/跳帧槽位（与 db 缺帧 1:1；旧链此处空指针解引用 UB，新链安全跳过）
            const int nvar = finfo.vars.size();
            for (int ii = 0; ii < nvar; ++ii)
            {
                const MxFrameVarInfo& varinfo = finfo.vars.at(ii);
                if (varinfo.varName == var)
                {
                    //打开文件
                    bool isopen = openFileStatus(finfo.file);
                    if (!isopen)
                        return;

                    std::vector<int> targetIds;
                    targetIds.reserve(ids.size());
                    for (int id : ids)
                        targetIds.push_back(id);

                    std::vector<MxdbReader::MxdbVariableValue> values;
                    if (!readVariableValuesHelper(finfo.file, varinfo, targetIds, values))
                        return;

                    // 如果按目标 ID 过滤后为空，尝试读取全部，看看有效 entity 集合与 ids 的交集
                    if (values.empty() && !ids.isEmpty()) {
                        std::vector<MxdbReader::MxdbVariableValue> allValues;
                        if (readVariableValuesHelper(finfo.file, varinfo, {}, allValues)) {
                            QSet<int> validIds;
                            for (const auto& v : allValues) validIds.insert(v.entityId);
                            QSet<int> pickIds;
                            for (int id : ids) pickIds.insert(id);
                            QSet<int> inter = validIds & pickIds;

                            if (inter.isEmpty()) {
                                QString objType = (varinfo.varType == 0) ? QString("节点") : QString("单元");
                                mGlobalSignals::getInstance()->outputMessageSig(
                                    2,
                                    QString("当前拾取的%1不在变量[%2]的有效范围内，请重新拾取。")
                                    .arg(objType).arg(var),
                                    true);
                            }
                        }
                    }

                    //获取分量数
                    const int ncompo = varinfo.nCompo;

                    //生成X数据
                    xvalues.append(finfo.frameTime);

                    //获取当前变量中的变量个数
                    const int nresult = varinfo.varCount;
                    for (int k = 0; k < nresult; ++k)
                    {
                        //获取层数及层索引
                        const int nlayer = varinfo.varLayer.at(k);
                        //计算分量值个数
                        int nval;
                        if (nlayer == 0)
                        {
                            if (ncompo == 0)
                                nval = 1;
                            else
                                nval = ncompo;
                        }
                        else
                        {
                            if (ncompo == 0)
                                nval = nlayer;
                            else
                                nval = ncompo * nlayer;
                        }

                        // 计算当前 shape 在 value 数组中的偏移
                        int offset = 0;
                        for (int kk = 0; kk < k; ++kk)
                        {
                            const int prevLayer = varinfo.varLayer.at(kk);
                            const int prevNval = (prevLayer == 0) ? (ncompo == 0 ? 1 : ncompo) : (ncompo == 0 ? prevLayer : ncompo * prevLayer);
                            offset += prevNval;
                        }

                        //读取变量值
                        for (const auto& v : values)
                        {
                            const int id = v.entityId;
                            if (ids.contains(id))
                            {
                                if (offset + nval > static_cast<int>(v.realValues.size()))
                                    continue;

                                const double* val = v.realValues.data() + offset;
                                const double* val1 = v.imagValues.data() + offset;

                                for (CurveKey timeCurve : timeCurves)
                                {
                                    const int layerindex = varinfo.varLayerNames1.at(k).indexOf(timeCurve.layer);
                                    if (nlayer > 0 && layerindex < 0)
                                        continue;

                                    //曲线名称
                                    QString cname = QString("Time-%1_%2-ID%3").arg(var).arg(timeCurve.toString()).arg(id);
                                    QVector<QString> vec = idCurNames.value(id);
                                    if (!vec.contains(cname))
                                    {
                                        vec.push_back(cname);
                                        idCurNames.insert(id, vec);
                                    }

                                    //获取当前分量的索引
                                    const int compoi = varinfo.compoNames.indexOf(timeCurve.component);
                                    bool isMag = (timeCurve.component == "Mag" || timeCurve.component == "Mag cos(wt+phase)");
                                    if (ncompo > 0 && compoi < 0 && !(isMag && nval == 3))
                                        continue;

                                    //计算分量的索引
                                    int valindex;
                                    if (isMag && nval == 3)
                                    {
                                        valindex = -1;  // Mag 合量走特殊分支
                                    }
                                    else if (nlayer == 0)
                                    {
                                        if (ncompo == 0)
                                            valindex = 0;
                                        else
                                            valindex = compoi;
                                    }
                                    else
                                    {
                                        if (ncompo == 0)
                                            valindex = layerindex;
                                        else
                                            valindex = ncompo * layerindex + compoi;
                                    }

                                    if (valindex < -1 || valindex >= nval)
                                        continue;

                                    //取值
                                    double tempval;
                                    if (timeCurve.cplx == QString("实部"))
                                        tempval = val[valindex];
                                    else if (timeCurve.cplx == QString("虚部"))
                                        tempval = val1[valindex];
                                    else if (timeCurve.cplx == QString("幅值"))
                                    {
                                        double v0 = val[valindex];
                                        double v1 = val1[valindex];
                                        tempval = sqrt(v0 * v0 + v1 * v1);
                                    }
                                    else if (timeCurve.cplx == QString("相位"))
                                    {
                                        double v0 = val[valindex];
                                        double v1 = val1[valindex];

                                        const double PI = std::acos(-1);

                                        double phase_rad = std::atan2(v1, v0);
                                        double phase_deg = phase_rad * 180.0 / PI;
                                        phase_deg = std::fmod(phase_deg, 360.0);
                                        if (phase_deg < 0) {
                                            phase_deg += 360.0;
                                        }
                                        if (std::abs(phase_deg - 360.0) < 1e-10) {
                                            phase_deg = 0.0;
                                        }

                                        tempval = phase_deg;
                                    }
                                    else
                                    {
                                        if (valindex == -1 && nval == 3 && timeCurve.component == "Mag")
                                        {
                                            tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2] +
                                                val1[0] * val1[0] + val1[1] * val1[1] + val1[2] * val1[2]);
                                        }
                                        else if (valindex == -1 && nval == 3 && timeCurve.component == "Mag cos(wt+phase)")
                                        {
                                            tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2]);
                                        }
                                        else
                                        {
                                            tempval = val[valindex];
                                        }
                                    }
                                    //存储
                                    QVector<double> tempvec;
                                    if (yvalues.contains(cname))
                                        tempvec = yvalues.value(cname);
                                    tempvec.append(tempval);
                                    yvalues.insert(cname, tempvec);
                                }
                            }
                        }
                    }

                    for (int id : ids)
                    {
                        QVector<QString> vec = idCurNames.value(id);
                        for (auto it : vec)
                        {
                            cnames.push_back(it);
                        }
                    }
                }
            }
        }
    }
    void mIMxdbFile1::readIDVarCurve(const QString& pname, const QString& var, QList<CurveKey> idCurves, const QVector<int>& ids, const set<int>& frameIds, QStringList& cnames, QHash<QString, QHash<int, double>>& yvalues, QString caseName)
    {
        // X1 1d-B：元数据源换帧表登记处（db 退役）——曲线族逐帧取
        // 文件/工况/时间/变量表
        QVector<MxFrameEntryInfo> frameTable;
        if (!findPostFrameTable(pname, frameTable))
            return;

        if (ids.isEmpty())
            return;

        QHash<int, QVector<QString>> idCurNames{};

        const int nframe = frameTable.size();
        for (int i = 0; i < nframe; ++i)
        {
            const MxFrameEntryInfo& finfo = frameTable.at(i);
            if (finfo.file.isEmpty())
                continue; // 失败/跳帧槽位（与 db 缺帧 1:1；旧链此处空指针解引用 UB，新链安全跳过）
            if (finfo.caseName.compare(caseName) == 0)
            {
                if (frameIds.find(finfo.frameNum) != frameIds.end())
                {
                    const int nvar = finfo.vars.size();
                    for (int ii = 0; ii < nvar; ++ii)
                    {
                        const MxFrameVarInfo& varinfo = finfo.vars.at(ii);
                        if (varinfo.varName == var)
                        {
                            //打开文件
                            bool isopen = openFileStatus(finfo.file);
                            if (!isopen)
                                return;

                            std::vector<int> targetIds;
                            targetIds.reserve(ids.size());
                            for (int id : ids)
                                targetIds.push_back(id);

                            std::vector<MxdbReader::MxdbVariableValue> values;
                            if (!readVariableValuesHelper(finfo.file, varinfo, targetIds, values))
                                return;

                            //获取分量数
                            const int ncompo = varinfo.nCompo;

                            //获取当前变量中的变量个数
                            const int nresult = varinfo.varCount;
                            for (int k = 0; k < nresult; ++k)
                            {
                                //获取层数及层索引
                                const int nlayer = varinfo.varLayer.at(k);
                                //计算分量值个数及所需值的索引
                                int nval;
                                if (nlayer == 0)
                                {
                                    if (ncompo == 0)
                                        nval = 1;
                                    else
                                        nval = ncompo;
                                }
                                else
                                {
                                    if (ncompo == 0)
                                        nval = nlayer;
                                    else
                                        nval = ncompo * nlayer;
                                }

                                // 计算当前 shape 在 value 数组中的偏移
                                int offset = 0;
                                for (int kk = 0; kk < k; ++kk)
                                {
                                    const int prevLayer = varinfo.varLayer.at(kk);
                                    const int prevNval = (prevLayer == 0) ? (ncompo == 0 ? 1 : ncompo) : (ncompo == 0 ? prevLayer : ncompo * prevLayer);
                                    offset += prevNval;
                                }

                                //读取变量值
                                for (const auto& v : values)
                                {
                                    const int id = v.entityId;
                                    if (ids.contains(id))
                                    {
                                        if (offset + nval > static_cast<int>(v.realValues.size()))
                                            continue;

                                        const double* val = v.realValues.data() + offset;
                                        const double* val1 = v.imagValues.data() + offset;

                                        for (CurveKey idCurve : idCurves)
                                        {
                                            const int layerindex = varinfo.varLayerNames1.at(k).indexOf(idCurve.layer);

                                            //曲线名称
                                            QString cname = QString("ID-%1_%2-f%3").arg(var).arg(idCurve.toString()).arg(finfo.frameNum);
                                            QVector<QString> vec = idCurNames.value(id);
                                            if (!vec.contains(cname))
                                            {
                                                vec.push_back(cname);
                                                idCurNames.insert(id, vec);
                                            }

                                            //获取当前分量的索引
                                            const int compoi = varinfo.compoNames.indexOf(idCurve.component);
                                            //计算分量的索引
                                            int valindex;
                                            if (nlayer == 0)
                                            {
                                                if (ncompo == 0)
                                                    valindex = 0;
                                                else
                                                    valindex = compoi;
                                            }
                                            else
                                            {
                                                if (ncompo == 0)
                                                    valindex = layerindex + compoi;
                                                else
                                                    valindex = ncompo * layerindex + compoi;
                                            }
                                            //取值
                                            double tempval;
                                            if (idCurve.cplx == QString("实部"))
                                                tempval = val[valindex];
                                            else if (idCurve.cplx == QString("虚部"))
                                                tempval = val1[valindex];
                                            else if (idCurve.cplx == QString("幅值"))
                                            {
                                                double v0 = val[valindex];
                                                double v1 = val1[valindex];
                                                tempval = sqrt(v0 * v0 + v1 * v1);
                                            }
                                            else if (idCurve.cplx == QString("相位"))
                                            {
                                                double v0 = val[valindex];
                                                double v1 = val1[valindex];
                                                tempval = atan(v1 / v0) * 180 / 3.1415926 + 180;
                                            }
                                            else
                                            {
                                                if (valindex == -1 && nval == 3 && idCurve.component == "Mag")
                                                {
                                                    tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2] +
                                                        val1[0] * val1[0] + val1[1] * val1[1] + val1[2] * val1[2]);
                                                }
                                                else if (valindex == -1 && nval == 3 && idCurve.component == "Mag cos(wt+phase)")
                                                {
                                                    tempval = sqrt(val[0] * val[0] + val[1] * val[1] + val[2] * val[2]);
                                                }
                                                else
                                                {
                                                    tempval = val[valindex];
                                                }
                                            }
                                            //存储

                                            QHash<int, double> tempvec;
                                            if (yvalues.contains(cname))
                                                tempvec = yvalues.value(cname);
                                            tempvec.insert(id, tempval);
                                            yvalues.insert(cname, tempvec);

                                            if (idCurve.component.isEmpty())
                                            {
                                                //曲线名称
                                                QString cname = QString("ID-%1_%2-f%3").arg(id).arg(var).arg(idCurve.toString()).arg(finfo.frameNum);
                                                QVector<QString> vec = idCurNames.value(id);
                                                if (!vec.contains(cname))
                                                {
                                                    vec.push_back(cname);
                                                    idCurNames.insert(id, vec);
                                                }
                                                QHash<int, double> tempvec;
                                                if (yvalues.contains(cname))
                                                    tempvec = yvalues.value(cname);
                                                tempvec.insert(id, val[0]);
                                                yvalues.insert(cname, tempvec);
                                            }
                                        }
                                    }
                                }
                            }

                            for (int id : ids)
                            {
                                QVector<QString> vec = idCurNames.value(id);
                                for (auto it : vec)
                                {
                                    cnames.push_back(it);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    void mIMxdbFile1::run()
    {
        slot_importAllMxDbFile();
    }

    bool mIMxdbFile1::openFileStatus(const QString& fname)
    {
        _mutex_for_mulitfile_read.lock();

        QFile dbFile(fname);
        if (!dbFile.exists())
        {
            if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
            {
                mGlobalSignals::getInstance()->outputMessageSig(1, QString("文件%1不存在！").arg(fname));
            }
            else
            {
                mGlobalSignals::getInstance()->outputMessageSig(1, QString("File %1 does not exist!").arg(fname));
            }
            _mutex_for_mulitfile_read.unlock();
            return false;
        }

        //同帧文件已缓存打开：版本随缓存 reader 取，跳过版本嗅探/产品线探测与重复 open
        if (_frameReader && _frameReaderFile == fname)
        {
            _version = _frameReader->version();
            _mutex_for_mulitfile_read.unlock();
            return true;
        }

        // 先读取文件版本号，用于选择正确的 MxdbReader
        uint32_t fileVersion = 0;
        {
            std::ifstream versionStream;
#ifdef _WIN32
            versionStream.open(fname.toStdWString(), std::ios::in | std::ios::binary);
#else
            versionStream.open(fname.toLocal8Bit().constData(), std::ios::in | std::ios::binary);
#endif
            if (versionStream) {
                int v = 0;
                versionStream.read(reinterpret_cast<char*>(&v), sizeof(int));
                fileVersion = static_cast<uint32_t>(v);
            }
        }

        // 旧版 201/202 不依赖坐标精度区分产品线，直接使用 NewSingleMxdbReader；
        // 新版 601/602 记录式格式与产品线无关，同样跳过探测
        if (fileVersion != 0xA1B1C201 && fileVersion != 0xA1B1C202
            && fileVersion != 0xA1B1C601 && fileVersion != 0xA1B1C602)
        {
            // 若调用者未设置产品线，先根据文件内容自动判断。
            // 显式 v05/v06 与隐式/电机使用不同坐标精度，必须选对 Reader。
            if (_productLine == 0)
            {
                // 缓存命中时直接复用探测结果，不重复试算
                if (!lookupProductLineCache(fname, _productLine))
                {
                    _productLine = detectProductLine(fname);
                    storeProductLineCache(fname, _productLine);
                }
            }
        }

        std::ifstream fs;
        std::unique_ptr<MxdbReaderBase> reader = createMxdbReader(fs, fileVersion);
        if (!reader->open(fname.toStdWString()))
        {
            if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
            {
                mGlobalSignals::getInstance()->outputMessageSig(2, QString("文件%1打开失败！").arg(fname));
            }
            else
            {
                mGlobalSignals::getInstance()->outputMessageSig(2, QString("File %1 open failed!").arg(fname));
            }
            _mutex_for_mulitfile_read.unlock();
            return false;
        }

        _version = reader->version();

        // 经典格式支持到 v06（0xA1B1C106，含部件材料/截面名与集合块），201/202 为旧版单文件格式，
        // 601/602 为新版记录式格式（v07.mxdb 规范，主链路在 mMxdbThread，此处放行防其它入口误报版本错误）
        if (_version > 0xA1B1C106 && _version != 0xA1B1C201 && _version != 0xA1B1C202
            && _version != 0xA1B1C601 && _version != 0xA1B1C602)
        {
            if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
            {
                mGlobalSignals::getInstance()->outputMessageSig(2, QString("文件%1版本错误！").arg(fname));
            }
            else
            {
                mGlobalSignals::getInstance()->outputMessageSig(2, QString("File %1 version error!").arg(fname));
            }
            _mutex_for_mulitfile_read.unlock();
            return false;
        }

        _mutex_for_mulitfile_read.unlock();
        return true;
    }

    bool mIMxdbFile1::readInitModelDatas(MxNewChainSession* newChain)
    {
        std::ifstream fs;
        std::unique_ptr<MxdbReaderBase> reader = createMxdbReader(fs, _version);

        if (!reader->open(_initFileName.toStdWString()))
            return false;


        MxdbInitialFrame frame;
        try {
            frame = reader->readInitialFrame();
        } catch (const std::exception& e) {
            // 损坏文件可抛 bad_alloc 等；交由上游"初始构型读取失败"提示中止导入
            qWarning() << "mIMxdbFile1::readInitModelDatas: readInitialFrame exception:" << e.what();
            return false;
        }
        // 新链（D 阶段起唯一链路）：桥翻译+V2 数据面积累（X1 1d-C 起
        // session-only；失败走调用处"读取失败，导入中止"通用语义）
        return newChain->projectInitial(frame);
    }


    bool mIMxdbFile1::isSameNode(int* ids, std::vector<int> poss)
    {
        if (ids == nullptr)
            return false;

        std::set<int> temp{};
        for (auto pos : poss)
        {
            temp.insert(ids[pos]);
        }

        if (temp.size() == 1)
            return true;

        return false;
    }
    void mIMxdbFile1::d3h20ToD3p15(int* ids, std::vector<int>& nodeIds)
    {
        if (ids == nullptr)
            return;

        nodeIds.resize(15);
        nodeIds[0] = ids[3];
        nodeIds[1] = ids[2];
        nodeIds[2] = ids[6];

        nodeIds[3] = ids[0];
        nodeIds[4] = ids[1];
        nodeIds[5] = ids[5];

        nodeIds[6] = ids[10];
        nodeIds[7] = ids[18];
        nodeIds[8] = ids[19];

        nodeIds[9] = ids[8];
        nodeIds[10] = ids[17];
        nodeIds[11] = ids[16];

        nodeIds[12] = ids[11];
        nodeIds[13] = ids[9];
        nodeIds[14] = ids[13];
    }
}
