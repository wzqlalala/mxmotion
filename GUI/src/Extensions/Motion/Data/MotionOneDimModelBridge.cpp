#pragma execution_character_set("utf-8")

#include "MotionOneDimModelBridge.h"
#include "MotionJsonBridge.h"
#include "mMotionElectroImport.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#include "motion/third_party/stb/stb_image.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTextStream>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace MxMotionExt
{
    namespace
    {
        quint16 readLe16(const uchar* p)
        {
            return quint16(p[0]) | (quint16(p[1]) << 8);
        }

        quint32 readLe32(const uchar* p)
        {
            return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
        }

        void appendLe16(QByteArray& out, quint16 v)
        {
            out.append(char(v & 0xFF));
            out.append(char((v >> 8) & 0xFF));
        }

        void appendLe32(QByteArray& out, quint32 v)
        {
            out.append(char(v & 0xFF));
            out.append(char((v >> 8) & 0xFF));
            out.append(char((v >> 16) & 0xFF));
            out.append(char((v >> 24) & 0xFF));
        }

        quint32 computeCrc32(const QByteArray& data)
        {
            quint32 crc = 0xFFFFFFFFu;
            const uchar* bytes = reinterpret_cast<const uchar*>(data.constData());
            const int n = data.size();
            for (int i = 0; i < n; ++i) {
                crc ^= quint32(bytes[i]);
                for (int b = 0; b < 8; ++b)
                    crc = (crc >> 1) ^ (0xEDB88320u & (-(qint32(crc & 1u))));
            }
            return ~crc;
        }

        bool extractModelDescriptionFromZipBytes(const QByteArray& zipBytes,
                                                 QByteArray& outXml,
                                                 QString& outError)
        {
            const int total = zipBytes.size();
            if (total < 30) {
                outError = QStringLiteral("FMU 压缩包字节长度不足。");
                return false;
            }
            const uchar* raw = reinterpret_cast<const uchar*>(zipBytes.constData());

            auto isModelDescName = [](const QString& entryName) {
                const QString norm = QDir::fromNativeSeparators(entryName).trimmed();
                return norm.compare(QStringLiteral("modelDescription.xml"), Qt::CaseInsensitive) == 0
                    || norm.endsWith(QStringLiteral("/modelDescription.xml"), Qt::CaseInsensitive);
            };

            auto decodeLocalEntry = [&](int localOffset, quint16 methodHint, quint32 compSizeHint, quint32 uncompSizeHint) -> bool {
                if (localOffset < 0 || localOffset + 30 > total)
                    return false;
                if (readLe32(raw + localOffset) != 0x04034b50u)
                    return false;
                const quint16 method = readLe16(raw + localOffset + 8);
                quint32 compSize = readLe32(raw + localOffset + 18);
                quint32 uncompSize = readLe32(raw + localOffset + 22);
                if (compSize == 0 && compSizeHint > 0)
                    compSize = compSizeHint;
                if (uncompSize == 0 && uncompSizeHint > 0)
                    uncompSize = uncompSizeHint;
                const quint16 nameLen = readLe16(raw + localOffset + 26);
                const quint16 extraLen = readLe16(raw + localOffset + 28);
                const int dataOffset = localOffset + 30 + int(nameLen) + int(extraLen);
                if (dataOffset < 0 || dataOffset > total || qint64(dataOffset) + qint64(compSize) > qint64(total))
                    return false;

                const quint16 actualMethod = (method != 0) ? method : methodHint;
                if (actualMethod == 0) {
                    outXml = zipBytes.mid(dataOffset, int(compSize));
                    return !outXml.isEmpty();
                }
                if (actualMethod == 8) {
                    int decodedLen = 0;
                    char* decoded = stbi_zlib_decode_noheader_malloc(
                        zipBytes.constData() + dataOffset, int(compSize), &decodedLen);
                    if (!decoded || decodedLen <= 0) {
                        if (decoded) std::free(decoded);
                        outError = QStringLiteral("解压 FMU 内 modelDescription.xml (DEFLATE) 失败。");
                        return false;
                    }
                    outXml = QByteArray(decoded, decodedLen);
                    std::free(decoded);
                    return true;
                }
                outError = QStringLiteral("FMU 使用了暂不支持的 ZIP 压缩算法 (method=%1)。").arg(actualMethod);
                return false;
            };

            // 1) 优先从 ZIP 中央目录 (EOCD) 精确定位（天然兼容带 Data Descriptor flag bit 3 的流式打包 FMU）
            const int minEocdPos = std::max(0, total - 65557);
            int eocdPos = -1;
            for (int pos = total - 22; pos >= minEocdPos; --pos) {
                if (readLe32(raw + pos) == 0x06054b50u) {
                    eocdPos = pos;
                    break;
                }
            }
            if (eocdPos >= 0) {
                const quint16 cdCount = readLe16(raw + eocdPos + 10);
                const quint32 cdOffset = readLe32(raw + eocdPos + 16);
                int cur = int(cdOffset);
                for (quint16 i = 0; i < cdCount && cur + 46 <= total; ++i) {
                    if (readLe32(raw + cur) != 0x02014b50u)
                        break;
                    const quint16 method = readLe16(raw + cur + 10);
                    const quint32 compSize = readLe32(raw + cur + 20);
                    const quint32 uncompSize = readLe32(raw + cur + 24);
                    const quint16 nameLen = readLe16(raw + cur + 28);
                    const quint16 extraLen = readLe16(raw + cur + 30);
                    const quint16 commentLen = readLe16(raw + cur + 32);
                    const quint32 localHeaderOff = readLe32(raw + cur + 42);
                    if (cur + 46 + int(nameLen) > total)
                        break;
                    const QString entryName = QString::fromUtf8(zipBytes.constData() + cur + 46, int(nameLen));
                    if (isModelDescName(entryName)) {
                        if (decodeLocalEntry(int(localHeaderOff), method, compSize, uncompSize))
                            return true;
                    }
                    cur += 46 + int(nameLen) + int(extraLen) + int(commentLen);
                }
            }

            // 2) 顺序扫描 Local File Header 兜底
            int pos = 0;
            while (pos + 30 <= total) {
                if (readLe32(raw + pos) != 0x04034b50u)
                    break;
                const quint16 method = readLe16(raw + pos + 8);
                const quint32 compSize = readLe32(raw + pos + 18);
                const quint32 uncompSize = readLe32(raw + pos + 22);
                const quint16 nameLen = readLe16(raw + pos + 26);
                const quint16 extraLen = readLe16(raw + pos + 28);
                if (pos + 30 + int(nameLen) > total)
                    break;
                const QString entryName = QString::fromUtf8(zipBytes.constData() + pos + 30, int(nameLen));
                if (isModelDescName(entryName)) {
                    if (decodeLocalEntry(pos, method, compSize, uncompSize))
                        return true;
                }
                if (compSize == 0 && (nameLen + extraLen) == 0)
                    break;
                pos += 30 + int(nameLen) + int(extraLen) + int(compSize);
            }

            if (outError.isEmpty())
                outError = QStringLiteral("FMU 归档中未找到 modelDescription.xml。");
            return false;
        }

        QByteArray buildSingleEntryStoredZip(const QString& entryPath, const QByteArray& content)
        {
            const QByteArray nameUtf8 = entryPath.toUtf8();
            const quint32 crc = computeCrc32(content);
            const quint32 sz = quint32(content.size());
            const quint16 nameLen = quint16(nameUtf8.size());

            QByteArray zip;
            zip.reserve(content.size() + 256);

            // Local file header
            appendLe32(zip, 0x04034b50u);
            appendLe16(zip, 20);       // version needed (2.0)
            appendLe16(zip, 0x0800u);  // UTF-8 filename flag
            appendLe16(zip, 0);        // method 0 = Stored
            appendLe16(zip, 0);        // mod time
            appendLe16(zip, 0);        // mod date
            appendLe32(zip, crc);
            appendLe32(zip, sz);
            appendLe32(zip, sz);
            appendLe16(zip, nameLen);
            appendLe16(zip, 0);
            zip.append(nameUtf8);
            zip.append(content);

            const quint32 cdOffset = quint32(zip.size());
            // Central directory file header
            appendLe32(zip, 0x02014b50u);
            appendLe16(zip, 20);
            appendLe16(zip, 20);
            appendLe16(zip, 0x0800u);
            appendLe16(zip, 0);
            appendLe16(zip, 0);
            appendLe16(zip, 0);
            appendLe32(zip, crc);
            appendLe32(zip, sz);
            appendLe32(zip, sz);
            appendLe16(zip, nameLen);
            appendLe16(zip, 0);
            appendLe16(zip, 0);
            appendLe16(zip, 0);
            appendLe16(zip, 0);
            appendLe32(zip, 0);
            appendLe32(zip, 0); // local header offset
            zip.append(nameUtf8);

            const quint32 cdSize = quint32(zip.size()) - cdOffset;
            // End of central directory
            appendLe32(zip, 0x06054b50u);
            appendLe16(zip, 0);
            appendLe16(zip, 0);
            appendLe16(zip, 1);
            appendLe16(zip, 1);
            appendLe32(zip, cdSize);
            appendLe32(zip, cdOffset);
            appendLe16(zip, 0);
            return zip;
        }

        QString normalizeSemanticToken(const QString& raw)
        {
            QString s = raw.trimmed().toLower();
            // 保留最后一段变量名与全名联合判断，先去除非字母数字
            s.remove(QRegularExpression(QStringLiteral("[^a-z0-9]")));
            return s;
        }

        QString leafSemanticToken(const QString& raw)
        {
            const QString s = raw.trimmed();
            static const QRegularExpression sepRe(QStringLiteral("[./:\\[\\]]"));
            const QStringList parts = s.split(sepRe, QString::SkipEmptyParts);
            return normalizeSemanticToken(parts.isEmpty() ? s : parts.back());
        }

        double unitScaleForTargetField(const QString& paramUnitRaw,
                                       const QString& collection,
                                       const QString& field)
        {
            const QString u = paramUnitRaw.trimmed();
            if (u.isEmpty())
                return 1.0;

            if (field == QLatin1String("inductanceMh")) {
                if (u.compare(QStringLiteral("H"), Qt::CaseInsensitive) == 0)
                    return 1000.0;
                if (u.compare(QStringLiteral("uH"), Qt::CaseInsensitive) == 0
                    || u == QStringLiteral("μH"))
                    return 0.001;
            }
            if (field == QLatin1String("capacitanceMf")) {
                if (u.compare(QStringLiteral("F"), Qt::CaseInsensitive) == 0)
                    return 1000.0;
                if (u.compare(QStringLiteral("uF"), Qt::CaseInsensitive) == 0
                    || u == QStringLiteral("μF"))
                    return 0.001;
            }
            if (collection == QLatin1String("electricMotors") && field == QLatin1String("viscousDamping")) {
                // 内核 viscousDamping 工程单位为 N·mm·s/rad；若 FMI 给出 N·m·s/rad 则乘以 1000
                const QString ul = u.toLower();
                if ((ul.contains(QStringLiteral("n.m")) || ul.contains(QStringLiteral("n·m")) || ul.contains(QStringLiteral("nm")))
                    && !ul.contains(QStringLiteral("mm"))) {
                    return 1000.0;
                }
            }
            return 1.0;
        }

        bool parseFmiOrParamXml(const QByteArray& xmlBytes,
                                const QString& fallbackName,
                                OneDimModelPackage& outPkg,
                                QString& outError)
        {
            QXmlStreamReader xml(xmlBytes);
            outPkg.parameters.clear();
            outPkg.inputPorts.clear();
            outPkg.outputPorts.clear();

            bool sawRoot = false;
            bool inScalarVariable = false;
            QString svName, svVr, svCausality, svVariability, svDesc;
            QString svType = QStringLiteral("Real");
            QString svStart, svUnit, svMin, svMax;
            bool svHasChildType = false;

            auto commitVariable = [&]() {
                if (svName.trimmed().isEmpty())
                    return;
                const QString caus = svCausality.trimmed().toLower();
                const QString varb = svVariability.trimmed().toLower();
                if (caus == QLatin1String("input")) {
                    OneDimPortItem port;
                    port.name = svName.trimmed();
                    port.causality = QStringLiteral("input");
                    port.dataType = svType;
                    port.unit = svUnit;
                    port.description = svDesc;
                    outPkg.inputPorts.append(port);
                } else if (caus == QLatin1String("output")) {
                    OneDimPortItem port;
                    port.name = svName.trimmed();
                    port.causality = QStringLiteral("output");
                    port.dataType = svType;
                    port.unit = svUnit;
                    port.description = svDesc;
                    outPkg.outputPorts.append(port);
                } else if (caus == QLatin1String("parameter")
                           || caus == QLatin1String("structuralparameter")
                           || caus == QLatin1String("calculatedparameter")
                           || (caus.isEmpty() && (varb == QLatin1String("fixed") || varb == QLatin1String("tunable")))) {
                    OneDimParameterItem item;
                    item.name = svName.trimmed();
                    item.valueType = svType;
                    item.defaultValue = svStart.isEmpty() ? QStringLiteral("0") : svStart;
                    item.currentValue = item.defaultValue;
                    item.unit = svUnit;
                    item.minValue = svMin;
                    item.maxValue = svMax;
                    item.description = svDesc;
                    item.valueReference = svVr;
                    item.category = MotionOneDimModelBridge::classifyParameterCategory(item.name, item.unit, item.description);
                    outPkg.parameters.append(item);
                }
            };

            auto attrStr = [](const QXmlStreamAttributes& a, const QString& key, const QString& defVal = QString()) -> QString {
                return a.hasAttribute(key) ? a.value(key).toString() : defVal;
            };

            while (!xml.atEnd()) {
                const auto tok = xml.readNext();
                if (tok == QXmlStreamReader::StartElement) {
                    const QString tag = xml.name().toString();
                    const auto attrs = xml.attributes();
                    if (!sawRoot) {
                        sawRoot = true;
                        if (tag.compare(QStringLiteral("fmiModelDescription"), Qt::CaseInsensitive) == 0) {
                            outPkg.fmiVersion = attrStr(attrs, QStringLiteral("fmiVersion"), QStringLiteral("2.0"));
                            outPkg.modelName = attrStr(attrs, QStringLiteral("modelName"), fallbackName);
                            outPkg.guid = attrStr(attrs, QStringLiteral("guid"),
                                                  attrStr(attrs, QStringLiteral("instantiationToken")));
                            outPkg.generationTool = attrStr(attrs, QStringLiteral("generationTool"), QStringLiteral("FMI Export"));
                            outPkg.description = attrStr(attrs, QStringLiteral("description"));
                            continue;
                        } else {
                            outPkg.fmiVersion = attrStr(attrs, QStringLiteral("version"), QStringLiteral("XML-1D"));
                            outPkg.modelName = attrStr(attrs, QStringLiteral("modelName"),
                                                       attrStr(attrs, QStringLiteral("name"), fallbackName));
                            outPkg.generationTool = attrStr(attrs, QStringLiteral("tool"), QStringLiteral("1D Parameter XML"));
                            outPkg.description = attrStr(attrs, QStringLiteral("description"));
                        }
                    }

                    if (tag.compare(QStringLiteral("DefaultExperiment"), Qt::CaseInsensitive) == 0) {
                        bool stOk = false;
                        const double st = attrs.value(QStringLiteral("stepSize")).toDouble(&stOk);
                        if (stOk && st > 0.0 && std::isfinite(st))
                            outPkg.defaultStepSize = st;
                    } else if (tag.compare(QStringLiteral("ScalarVariable"), Qt::CaseInsensitive) == 0) {
                        inScalarVariable = true;
                        svHasChildType = false;
                        svName = attrs.value(QStringLiteral("name")).toString();
                        svVr = attrs.value(QStringLiteral("valueReference")).toString();
                        svCausality = attrs.value(QStringLiteral("causality")).toString();
                        svVariability = attrs.value(QStringLiteral("variability")).toString();
                        svDesc = attrs.value(QStringLiteral("description")).toString();
                        svType = QStringLiteral("Real");
                        svStart = attrs.value(QStringLiteral("start")).toString();
                        svUnit = attrs.value(QStringLiteral("unit")).toString();
                        svMin = attrs.value(QStringLiteral("min")).toString();
                        svMax = attrs.value(QStringLiteral("max")).toString();
                    } else if (inScalarVariable && (tag == QLatin1String("Real")
                                                 || tag == QLatin1String("Integer")
                                                 || tag == QLatin1String("Boolean")
                                                 || tag == QLatin1String("String"))) {
                        svHasChildType = true;
                        svType = tag;
                        if (attrs.hasAttribute(QStringLiteral("start")))
                            svStart = attrs.value(QStringLiteral("start")).toString();
                        if (attrs.hasAttribute(QStringLiteral("unit")))
                            svUnit = attrs.value(QStringLiteral("unit")).toString();
                        if (attrs.hasAttribute(QStringLiteral("min")))
                            svMin = attrs.value(QStringLiteral("min")).toString();
                        if (attrs.hasAttribute(QStringLiteral("max")))
                            svMax = attrs.value(QStringLiteral("max")).toString();
                    } else if (!inScalarVariable && (tag == QLatin1String("Float64")
                                                  || tag == QLatin1String("Float32")
                                                  || tag == QLatin1String("Int64")
                                                  || tag == QLatin1String("Int32")
                                                  || tag == QLatin1String("Int16")
                                                  || tag == QLatin1String("UInt32")
                                                  || tag == QLatin1String("Boolean")
                                                  || tag == QLatin1String("String"))) {
                        // FMI 3.0 变量直接以类型名作为标签
                        svName = attrs.value(QStringLiteral("name")).toString();
                        svVr = attrs.value(QStringLiteral("valueReference")).toString();
                        svCausality = attrs.value(QStringLiteral("causality")).toString();
                        svVariability = attrs.value(QStringLiteral("variability")).toString();
                        svDesc = attrs.value(QStringLiteral("description")).toString();
                        svType = (tag.startsWith(QLatin1String("Float"))) ? QStringLiteral("Real")
                               : (tag.contains(QLatin1String("Int")))     ? QStringLiteral("Integer")
                                                                          : tag;
                        svStart = attrs.value(QStringLiteral("start")).toString();
                        svUnit = attrs.value(QStringLiteral("unit")).toString();
                        svMin = attrs.value(QStringLiteral("min")).toString();
                        svMax = attrs.value(QStringLiteral("max")).toString();
                        commitVariable();
                        svName.clear();
                    } else if (tag.compare(QStringLiteral("Parameter"), Qt::CaseInsensitive) == 0) {
                        OneDimParameterItem item;
                        item.name = attrStr(attrs, QStringLiteral("name")).trimmed();
                        if (!item.name.isEmpty()) {
                            item.valueType = attrStr(attrs, QStringLiteral("type"), QStringLiteral("Real"));
                            item.defaultValue = attrStr(attrs, QStringLiteral("default"),
                                attrStr(attrs, QStringLiteral("value"),
                                    attrStr(attrs, QStringLiteral("start"), QStringLiteral("0"))));
                            item.currentValue = attrStr(attrs, QStringLiteral("value"), item.defaultValue);
                            item.unit = attrStr(attrs, QStringLiteral("unit"));
                            item.minValue = attrStr(attrs, QStringLiteral("min"));
                            item.maxValue = attrStr(attrs, QStringLiteral("max"));
                            item.description = attrStr(attrs, QStringLiteral("description"));
                            item.targetBinding = attrStr(attrs, QStringLiteral("targetBinding"),
                                attrStr(attrs, QStringLiteral("target")));
                            item.category = attrStr(attrs, QStringLiteral("category"));
                            if (item.category.isEmpty())
                                item.category = MotionOneDimModelBridge::classifyParameterCategory(item.name, item.unit, item.description);
                            outPkg.parameters.append(item);
                        }
                    } else if (tag.compare(QStringLiteral("Port"), Qt::CaseInsensitive) == 0
                               || tag.compare(QStringLiteral("InputPort"), Qt::CaseInsensitive) == 0
                               || tag.compare(QStringLiteral("OutputPort"), Qt::CaseInsensitive) == 0) {
                        OneDimPortItem p;
                        p.name = attrStr(attrs, QStringLiteral("name")).trimmed();
                        if (!p.name.isEmpty()) {
                            p.causality = tag.startsWith(QLatin1String("Output"), Qt::CaseInsensitive)
                                ? QStringLiteral("output")
                                : attrStr(attrs, QStringLiteral("causality"), QStringLiteral("input")).toLower();
                            p.dataType = attrStr(attrs, QStringLiteral("type"), QStringLiteral("Real"));
                            p.unit = attrStr(attrs, QStringLiteral("unit"));
                            p.motionBinding = attrStr(attrs, QStringLiteral("motionBinding"));
                            p.description = attrStr(attrs, QStringLiteral("description"));
                            if (p.causality == QLatin1String("output"))
                                outPkg.outputPorts.append(p);
                            else
                                outPkg.inputPorts.append(p);
                        }
                    }
                } else if (tok == QXmlStreamReader::EndElement) {
                    const QString tag = xml.name().toString();
                    if (inScalarVariable && tag.compare(QStringLiteral("ScalarVariable"), Qt::CaseInsensitive) == 0) {
                        Q_UNUSED(svHasChildType);
                        commitVariable();
                        inScalarVariable = false;
                        svName.clear();
                    }
                }
            }

            if (xml.hasError()) {
                outError = QStringLiteral("一维模型 XML 解析错误（第 %1 行）：%2")
                               .arg(xml.lineNumber())
                               .arg(xml.errorString());
                return false;
            }
            if (outPkg.modelName.isEmpty())
                outPkg.modelName = fallbackName;
            return true;
        }

        bool parseJsonParamDeck(const QByteArray& jsonBytes,
                                const QString& fallbackName,
                                OneDimModelPackage& outPkg,
                                QString& outError)
        {
            QJsonParseError err;
            const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
            if (err.error != QJsonParseError::NoError || !doc.isObject()) {
                outError = QStringLiteral("一维模型 JSON 参数卡解析失败：%1").arg(err.errorString());
                return false;
            }
            const QJsonObject root = doc.object();
            outPkg = OneDimModelPackage{};
            outPkg.fmiVersion = root.value(QStringLiteral("fmiVersion")).toString(QStringLiteral("JSON-1D"));
            outPkg.modelName = root.value(QStringLiteral("modelName")).toString(
                root.value(QStringLiteral("name")).toString(fallbackName));
            outPkg.guid = root.value(QStringLiteral("guid")).toString();
            outPkg.generationTool = root.value(QStringLiteral("generationTool")).toString(QStringLiteral("MxSim 1D Parameter Deck"));
            outPkg.description = root.value(QStringLiteral("description")).toString();
            outPkg.defaultStepSize = root.value(QStringLiteral("defaultStepSize")).toDouble(0.001);
            outPkg.autoSyncToSolver = root.value(QStringLiteral("autoSyncToSolver")).toBool(true);

            if (root.value(QStringLiteral("parameters")).isArray()) {
                for (const auto& v : root.value(QStringLiteral("parameters")).toArray()) {
                    const QJsonObject o = v.toObject();
                    OneDimParameterItem item;
                    item.name = o.value(QStringLiteral("name")).toString().trimmed();
                    if (item.name.isEmpty())
                        continue;
                    item.valueType = o.value(QStringLiteral("valueType")).toString(QStringLiteral("Real"));
                    const auto valToText = [](const QJsonValue& jv, const QString& fb = QString()) -> QString {
                        if (jv.isUndefined() || jv.isNull()) return fb;
                        if (jv.isString()) return jv.toString();
                        if (jv.isBool()) return jv.toBool() ? QStringLiteral("true") : QStringLiteral("false");
                        if (jv.isDouble()) return QString::number(jv.toDouble(), 'g', 12);
                        return fb;
                    };
                    item.defaultValue = valToText(o.value(QStringLiteral("defaultValue")),
                                                  valToText(o.value(QStringLiteral("value")), QStringLiteral("0")));
                    item.currentValue = valToText(o.value(QStringLiteral("currentValue")),
                                                  valToText(o.value(QStringLiteral("value")), item.defaultValue));
                    item.unit = o.value(QStringLiteral("unit")).toString();
                    item.minValue = valToText(o.value(QStringLiteral("minValue")));
                    item.maxValue = valToText(o.value(QStringLiteral("maxValue")));
                    item.description = o.value(QStringLiteral("description")).toString();
                    item.valueReference = o.value(QStringLiteral("valueReference")).toString();
                    item.targetBinding = o.value(QStringLiteral("targetBinding")).toString();
                    item.category = o.value(QStringLiteral("category")).toString();
                    if (item.category.isEmpty())
                        item.category = MotionOneDimModelBridge::classifyParameterCategory(item.name, item.unit, item.description);
                    outPkg.parameters.append(item);
                }
            } else {
                for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
                    if (it.value().isDouble() || it.value().isBool()) {
                        if (it.key() == QLatin1String("defaultStepSize") || it.key() == QLatin1String("autoSyncToSolver"))
                            continue;
                        OneDimParameterItem item;
                        item.name = it.key();
                        if (it.value().isBool()) {
                            item.valueType = QStringLiteral("Boolean");
                            item.defaultValue = it.value().toBool() ? QStringLiteral("true") : QStringLiteral("false");
                        } else {
                            item.valueType = QStringLiteral("Real");
                            item.defaultValue = QString::number(it.value().toDouble(), 'g', 12);
                        }
                        item.currentValue = item.defaultValue;
                        item.category = MotionOneDimModelBridge::classifyParameterCategory(item.name, QString(), QString());
                        outPkg.parameters.append(item);
                    }
                }
            }

            const auto readPorts = [](const QJsonArray& arr, const QString& defCausality) {
                QVector<OneDimPortItem> out;
                for (const auto& v : arr) {
                    const QJsonObject o = v.toObject();
                    OneDimPortItem p;
                    p.name = o.value(QStringLiteral("name")).toString(o.value(QStringLiteral("portName")).toString()).trimmed();
                    if (p.name.isEmpty())
                        continue;
                    p.causality = o.value(QStringLiteral("causality")).toString(defCausality);
                    p.dataType = o.value(QStringLiteral("dataType")).toString(QStringLiteral("Real"));
                    p.unit = o.value(QStringLiteral("unit")).toString();
                    p.motionBinding = o.value(QStringLiteral("motionBinding")).toString(o.value(QStringLiteral("motionPort")).toString());
                    p.description = o.value(QStringLiteral("description")).toString();
                    out.append(p);
                }
                return out;
            };
            outPkg.inputPorts = readPorts(root.value(QStringLiteral("inputPorts")).toArray(), QStringLiteral("input"));
            outPkg.outputPorts = readPorts(root.value(QStringLiteral("outputPorts")).toArray(), QStringLiteral("output"));
            return true;
        }

        bool parseScriptOrHeaderParamDeck(const QByteArray& textBytes,
                                          const QString& fallbackName,
                                          OneDimModelPackage& outPkg,
                                          QString& outError)
        {
            outPkg = OneDimModelPackage{};
            outPkg.fmiVersion = QStringLiteral("Simulink-Deck");
            outPkg.modelName = fallbackName;
            outPkg.generationTool = QStringLiteral("MATLAB/Simulink Parameter Script");

            const QString content = QString::fromUtf8(textBytes);
            const QStringList lines = content.split(QRegularExpression(QStringLiteral("[\r\n]+")), QString::SkipEmptyParts);
            static const QRegularExpression assignRe(
                QStringLiteral("^\\s*([A-Za-z_][A-Za-z0-9_.]*)\\s*=\\s*([+-]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][+-]?\\d+)?)\\s*;?\\s*(?:%|//)?\\s*(.*)$"));
            static const QRegularExpression defineRe(
                QStringLiteral("^\\s*#define\\s+([A-Za-z_][A-Za-z0-9_]*)\\s+([+-]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][+-]?\\d+)?)\\s*(?://|/\\*)?\\s*(.*)$"));
            static const QRegularExpression unitBracketRe(QStringLiteral("^\\[([^\\]]+)\\]\\s*(.*)$"));

            for (const QString& line : lines) {
                QRegularExpressionMatch m = assignRe.match(line);
                if (!m.hasMatch())
                    m = defineRe.match(line);
                if (!m.hasMatch())
                    continue;
                OneDimParameterItem item;
                item.name = m.captured(1).trimmed();
                item.valueType = QStringLiteral("Real");
                item.defaultValue = m.captured(2).trimmed();
                item.currentValue = item.defaultValue;
                QString comment = m.captured(3).trimmed();
                if (comment.endsWith(QStringLiteral("*/")))
                    comment.chop(2);
                const QRegularExpressionMatch um = unitBracketRe.match(comment);
                if (um.hasMatch()) {
                    item.unit = um.captured(1).trimmed();
                    item.description = um.captured(2).trimmed();
                } else {
                    item.description = comment.trimmed();
                }
                item.category = MotionOneDimModelBridge::classifyParameterCategory(item.name, item.unit, item.description);
                outPkg.parameters.append(item);
            }
            if (outPkg.parameters.isEmpty()) {
                outError = QStringLiteral("未在脚本/头文件中识别到有效的数值标量参数定义。");
                return false;
            }
            return true;
        }

        QJsonObject serializePackageMeta(const OneDimModelPackage& pkg)
        {
            QJsonObject meta;
            meta.insert(QStringLiteral("fmiVersion"), pkg.fmiVersion);
            meta.insert(QStringLiteral("modelName"), pkg.modelName);
            meta.insert(QStringLiteral("guid"), pkg.guid);
            meta.insert(QStringLiteral("generationTool"), pkg.generationTool);
            meta.insert(QStringLiteral("description"), pkg.description);
            meta.insert(QStringLiteral("defaultStepSize"), pkg.defaultStepSize);
            return meta;
        }

        QJsonArray serializeParametersArray(const QVector<OneDimParameterItem>& params)
        {
            QJsonArray arr;
            for (const auto& p : params) {
                QJsonObject o;
                o.insert(QStringLiteral("name"), p.name);
                o.insert(QStringLiteral("valueType"), p.valueType);
                o.insert(QStringLiteral("defaultValue"), p.defaultValue);
                o.insert(QStringLiteral("currentValue"), p.currentValue);
                if (!p.unit.isEmpty()) o.insert(QStringLiteral("unit"), p.unit);
                if (!p.minValue.isEmpty()) o.insert(QStringLiteral("minValue"), p.minValue);
                if (!p.maxValue.isEmpty()) o.insert(QStringLiteral("maxValue"), p.maxValue);
                if (!p.category.isEmpty()) o.insert(QStringLiteral("category"), p.category);
                if (!p.description.isEmpty()) o.insert(QStringLiteral("description"), p.description);
                if (!p.valueReference.isEmpty()) o.insert(QStringLiteral("valueReference"), p.valueReference);
                if (!p.targetBinding.isEmpty()) o.insert(QStringLiteral("targetBinding"), p.targetBinding);
                arr.append(o);
            }
            return arr;
        }

        QJsonArray serializePortDetails(const QVector<OneDimPortItem>& ports)
        {
            QJsonArray arr;
            for (const auto& p : ports) {
                QJsonObject o;
                o.insert(QStringLiteral("name"), p.name);
                o.insert(QStringLiteral("causality"), p.causality);
                o.insert(QStringLiteral("dataType"), p.dataType);
                if (!p.unit.isEmpty()) o.insert(QStringLiteral("unit"), p.unit);
                if (!p.motionBinding.isEmpty()) o.insert(QStringLiteral("motionBinding"), p.motionBinding);
                if (!p.description.isEmpty()) o.insert(QStringLiteral("description"), p.description);
                arr.append(o);
            }
            return arr;
        }

        bool applySingleBindingToMotionData(QJsonObject& motionData,
                                            const OneDimParameterItem& param,
                                            QString* outLogLine)
        {
            const QString bind = param.targetBinding.trimmed();
            if (bind.isEmpty())
                return false;
            const int colonIdx = bind.indexOf(QLatin1Char(':'));
            const int dotIdx = bind.indexOf(QLatin1Char('.'), colonIdx + 1);
            if (colonIdx <= 0 || dotIdx <= colonIdx + 1)
                return false;

            const QString collection = bind.left(colonIdx).trimmed();
            bool idOk = false;
            const int entityId = bind.mid(colonIdx + 1, dotIdx - colonIdx - 1).toInt(&idOk);
            const QString fieldPath = bind.mid(dotIdx + 1).trimmed();
            if (!idOk || entityId < 0 || fieldPath.isEmpty())
                return false;

            bool valOk = false;
            const double rawNum = param.currentValue.trimmed().toDouble(&valOk);
            const double scaledNum = valOk ? (rawNum * unitScaleForTargetField(param.unit, collection, fieldPath)) : 0.0;

            QJsonArray rows = motionData.value(collection).toArray();
            for (int i = 0; i < rows.size(); ++i) {
                QJsonObject row = rows[i].toObject();
                if (row.value(QStringLiteral("id")).toInt(-1) != entityId)
                    continue;

                // 支持衬套分量语法 stiffness.0..5 / damping.0..5
                const int subDot = fieldPath.indexOf(QLatin1Char('.'));
                if (subDot > 0) {
                    const QString arrKey = fieldPath.left(subDot);
                    bool idxOk = false;
                    const int compIdx = fieldPath.mid(subDot + 1).toInt(&idxOk);
                    if (!idxOk || !valOk || !std::isfinite(scaledNum))
                        return false;
                    QJsonArray arr = row.value(arrKey).toArray();
                    if (compIdx < 0 || compIdx >= arr.size())
                        return false;
                    arr[compIdx] = scaledNum;
                    row.insert(arrKey, arr);
                } else if (param.valueType == QLatin1String("Boolean")) {
                    const QString lv = param.currentValue.trimmed().toLower();
                    row.insert(fieldPath, (lv == QLatin1String("true") || lv == QLatin1String("1")));
                } else if (param.valueType == QLatin1String("String") && !valOk) {
                    row.insert(fieldPath, param.currentValue);
                } else {
                    if (!valOk || !std::isfinite(scaledNum))
                        return false;
                    if (param.valueType == QLatin1String("Integer"))
                        row.insert(fieldPath, int(std::llround(scaledNum)));
                    else
                        row.insert(fieldPath, scaledNum);
                }

                rows[i] = row;
                motionData.insert(collection, rows);
                if (outLogLine) {
                    *outLogLine = QStringLiteral("%1 = %2%3 -> %4[%5].%6 (%7)")
                                      .arg(param.name,
                                           param.currentValue,
                                           param.unit.isEmpty() ? QString() : (QStringLiteral(" ") + param.unit),
                                           collection)
                                      .arg(entityId)
                                      .arg(fieldPath,
                                           valOk ? QString::number(scaledNum, 'g', 10) : param.currentValue);
                }
                return true;
            }
            return false;
        }

        QByteArray generateFmi2ModelDescriptionXml(const OneDimModelPackage& pkg)
        {
            QByteArray bytes;
            QXmlStreamWriter w(&bytes);
            w.setAutoFormatting(true);
            w.setAutoFormattingIndent(2);
            w.writeStartDocument(QStringLiteral("1.0"));

            w.writeStartElement(QStringLiteral("fmiModelDescription"));
            w.writeAttribute(QStringLiteral("fmiVersion"),
                             (pkg.fmiVersion == QLatin1String("2.0") || pkg.fmiVersion == QLatin1String("3.0"))
                                 ? pkg.fmiVersion : QStringLiteral("2.0"));
            w.writeAttribute(QStringLiteral("modelName"),
                             pkg.modelName.isEmpty() ? QStringLiteral("MxMotion_1D_Subsystem") : pkg.modelName);
            w.writeAttribute(QStringLiteral("guid"),
                             pkg.guid.isEmpty() ? QStringLiteral("{8c4e1a90-5b2d-4f88-9c31-mxsimmotion1d}") : pkg.guid);
            w.writeAttribute(QStringLiteral("generationTool"),
                             pkg.generationTool.isEmpty() ? QStringLiteral("MxSim.Motion 1D-3D Parameter Bridge") : pkg.generationTool);
            w.writeAttribute(QStringLiteral("generationDateAndTime"),
                             QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
            if (!pkg.description.isEmpty())
                w.writeAttribute(QStringLiteral("description"), pkg.description);

            w.writeStartElement(QStringLiteral("CoSimulation"));
            w.writeAttribute(QStringLiteral("modelIdentifier"),
                             pkg.modelName.isEmpty() ? QStringLiteral("MxMotion_1D_Subsystem") : pkg.modelName);
            w.writeAttribute(QStringLiteral("canHandleVariableCommunicationStepSize"), QStringLiteral("true"));
            w.writeEndElement();

            w.writeStartElement(QStringLiteral("DefaultExperiment"));
            w.writeAttribute(QStringLiteral("startTime"), QStringLiteral("0.0"));
            w.writeAttribute(QStringLiteral("stepSize"),
                             QString::number(pkg.defaultStepSize > 0.0 ? pkg.defaultStepSize : 0.001, 'g', 8));
            w.writeEndElement();

            w.writeStartElement(QStringLiteral("ModelVariables"));
            int vrCounter = 1;
            for (const auto& p : pkg.parameters) {
                w.writeStartElement(QStringLiteral("ScalarVariable"));
                w.writeAttribute(QStringLiteral("name"), p.name);
                w.writeAttribute(QStringLiteral("valueReference"),
                                 p.valueReference.isEmpty() ? QString::number(vrCounter++) : p.valueReference);
                w.writeAttribute(QStringLiteral("causality"), QStringLiteral("parameter"));
                w.writeAttribute(QStringLiteral("variability"), QStringLiteral("tunable"));
                if (!p.description.isEmpty())
                    w.writeAttribute(QStringLiteral("description"), p.description);

                const QString tag = (p.valueType == QLatin1String("Integer")
                                  || p.valueType == QLatin1String("Boolean")
                                  || p.valueType == QLatin1String("String"))
                    ? p.valueType : QStringLiteral("Real");
                w.writeStartElement(tag);
                w.writeAttribute(QStringLiteral("start"), p.currentValue.isEmpty() ? p.defaultValue : p.currentValue);
                if (!p.unit.isEmpty() && tag == QLatin1String("Real"))
                    w.writeAttribute(QStringLiteral("unit"), p.unit);
                if (!p.minValue.isEmpty() && (tag == QLatin1String("Real") || tag == QLatin1String("Integer")))
                    w.writeAttribute(QStringLiteral("min"), p.minValue);
                if (!p.maxValue.isEmpty() && (tag == QLatin1String("Real") || tag == QLatin1String("Integer")))
                    w.writeAttribute(QStringLiteral("max"), p.maxValue);
                w.writeEndElement();
                w.writeEndElement(); // ScalarVariable
            }

            auto writePortVars = [&](const QVector<OneDimPortItem>& ports, const QString& caus) {
                for (const auto& port : ports) {
                    w.writeStartElement(QStringLiteral("ScalarVariable"));
                    w.writeAttribute(QStringLiteral("name"), port.name);
                    w.writeAttribute(QStringLiteral("valueReference"), QString::number(vrCounter++));
                    w.writeAttribute(QStringLiteral("causality"), caus);
                    w.writeAttribute(QStringLiteral("variability"), QStringLiteral("continuous"));
                    if (!port.description.isEmpty())
                        w.writeAttribute(QStringLiteral("description"), port.description);
                    w.writeStartElement(port.dataType.isEmpty() ? QStringLiteral("Real") : port.dataType);
                    if (caus == QLatin1String("input"))
                        w.writeAttribute(QStringLiteral("start"), QStringLiteral("0.0"));
                    if (!port.unit.isEmpty())
                        w.writeAttribute(QStringLiteral("unit"), port.unit);
                    w.writeEndElement();
                    w.writeEndElement();
                }
            };
            writePortVars(pkg.inputPorts, QStringLiteral("input"));
            writePortVars(pkg.outputPorts, QStringLiteral("output"));

            w.writeEndElement(); // ModelVariables
            w.writeStartElement(QStringLiteral("ModelStructure"));
            w.writeEndElement();
            w.writeEndElement(); // fmiModelDescription
            w.writeEndDocument();
            return bytes;
        }
    } // namespace

    bool OneDimParameterItem::isOverridden() const
    {
        const QString cur = currentValue.trimmed();
        const QString def = defaultValue.trimmed();
        if (cur == def)
            return false;
        if (valueType == QLatin1String("Real") || valueType == QLatin1String("Integer")) {
            bool ok1 = false, ok2 = false;
            const double v1 = cur.toDouble(&ok1);
            const double v2 = def.toDouble(&ok2);
            if (ok1 && ok2)
                return std::abs(v1 - v2) > 1e-11 * std::max({1.0, std::abs(v1), std::abs(v2)});
        }
        return true;
    }

    int OneDimModelPackage::overriddenCount() const
    {
        int cnt = 0;
        for (const auto& p : parameters) {
            if (p.isOverridden())
                ++cnt;
        }
        return cnt;
    }

    QString MotionOneDimModelBridge::classifyParameterCategory(const QString& name,
                                                               const QString& unit,
                                                               const QString& description)
    {
        const QString combined = (name + QLatin1Char(' ') + unit + QLatin1Char(' ') + description).toLower();
        if (combined.contains(QStringLiteral("kp")) || combined.contains(QStringLiteral("ki"))
            || combined.contains(QStringLiteral("kd")) || combined.contains(QStringLiteral("pid"))
            || combined.contains(QStringLiteral("gain")) || combined.contains(QStringLiteral("增益"))
            || combined.contains(QStringLiteral("闭环")) || combined.contains(QStringLiteral("controller"))) {
            return QStringLiteral("控制器增益");
        }
        if (combined.contains(QStringLiteral("bus")) || combined.contains(QStringLiteral("inverter"))
            || combined.contains(QStringLiteral("supply")) || combined.contains(QStringLiteral("chopper"))
            || combined.contains(QStringLiteral("capacit")) || combined.contains(QStringLiteral("母线"))
            || combined.contains(QStringLiteral("逆变")) || combined.contains(QStringLiteral("电源"))
            || combined.contains(QStringLiteral("pwm"))) {
            return QStringLiteral("伺服驱动与电源");
        }
        if (combined.contains(QStringLiteral("resist")) || combined.contains(QStringLiteral("induct"))
            || combined.contains(QStringLiteral("torque_const")) || combined.contains(QStringLiteral("torqueconst"))
            || combined.contains(QStringLiteral("back_emf")) || combined.contains(QStringLiteral("backemf"))
            || combined.contains(QStringLiteral("r_a")) || combined.contains(QStringLiteral("l_a"))
            || combined.contains(QStringLiteral("k_t")) || combined.contains(QStringLiteral("k_e"))
            || combined.contains(QStringLiteral("ohm")) || combined.contains(QStringLiteral("电枢"))
            || combined.contains(QStringLiteral("转矩常数")) || combined.contains(QStringLiteral("反电势"))
            || combined.contains(QStringLiteral("电机")) || combined.contains(QStringLiteral("motor"))) {
            return QStringLiteral("电机本体");
        }
        if (combined.contains(QStringLiteral("hyd")) || combined.contains(QStringLiteral("pressure"))
            || combined.contains(QStringLiteral("flow")) || combined.contains(QStringLiteral("valve"))
            || combined.contains(QStringLiteral("piston")) || combined.contains(QStringLiteral("mpa"))
            || combined.contains(QStringLiteral("l/min")) || combined.contains(QStringLiteral("液压"))
            || combined.contains(QStringLiteral("阀")) || combined.contains(QStringLiteral("油"))) {
            return QStringLiteral("液压与流体");
        }
        if (combined.contains(QStringLiteral("gear")) || combined.contains(QStringLiteral("ratio"))
            || combined.contains(QStringLiteral("stiff")) || combined.contains(QStringLiteral("damp"))
            || combined.contains(QStringLiteral("bushing")) || combined.contains(QStringLiteral("spring"))
            || combined.contains(QStringLiteral("传动")) || combined.contains(QStringLiteral("齿轮"))
            || combined.contains(QStringLiteral("刚度")) || combined.contains(QStringLiteral("阻尼"))) {
            return QStringLiteral("传动与机械");
        }
        return QStringLiteral("其他参数");
    }

    bool MotionOneDimModelBridge::parseOneDimModelFile(const QString& filePath,
                                                       OneDimModelPackage& outPkg,
                                                       QString& outError)
    {
        outError.clear();
        const QFileInfo fi(filePath.trimmed());
        if (!fi.exists() || !fi.isFile()) {
            outError = QStringLiteral("一维模型文件不存在：%1").arg(filePath);
            return false;
        }
        QFile file(fi.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            outError = QStringLiteral("无法打开一维模型文件：%1").arg(file.errorString());
            return false;
        }
        const QByteArray rawBytes = file.readAll();
        file.close();
        if (rawBytes.isEmpty()) {
            outError = QStringLiteral("一维模型文件为空：%1").arg(fi.fileName());
            return false;
        }

        const QString ext = fi.suffix().toLower();
        const QString baseName = fi.completeBaseName();

        // 1) .fmu 或 ZIP 头 (PK\x03\x04)
        if (ext == QLatin1String("fmu") || (rawBytes.size() >= 4 && rawBytes.startsWith("PK\x03\x04"))) {
            QByteArray xmlBytes;
            if (!extractModelDescriptionFromZipBytes(rawBytes, xmlBytes, outError))
                return false;
            return parseFmiOrParamXml(xmlBytes, baseName, outPkg, outError);
        }

        // 2) .xml 或 XML 头
        const QByteArray trimmed = rawBytes.trimmed();
        if (ext == QLatin1String("xml") || trimmed.startsWith('<'))
            return parseFmiOrParamXml(rawBytes, baseName, outPkg, outError);

        // 3) .json 参数卡
        if (ext == QLatin1String("json") || trimmed.startsWith('{'))
            return parseJsonParamDeck(rawBytes, baseName, outPkg, outError);

        // 4) MATLAB / Simulink 参数脚本 (.m) 或 C 头文件 (.h/.hpp)
        return parseScriptOrHeaderParamDeck(rawBytes, baseName, outPkg, outError);
    }

    QVector<ThreeDimParamTargetOption> MotionOneDimModelBridge::availableThreeDimParameterTargets(
        const MotionOcc::NativeMotionDocument& doc)
    {
        QVector<ThreeDimParamTargetOption> out;
        auto addOpt = [&](const QString& col, int id, const QString& entityName,
                          const QString& field, const QString& fieldLabel,
                          const QString& unit, double val, const QString& category) {
            ThreeDimParamTargetOption opt;
            opt.bindingKey = QStringLiteral("%1:%2.%3").arg(col).arg(id).arg(field);
            opt.displayLabel = QStringLiteral("%1 · %2%3")
                                   .arg(entityName, fieldLabel,
                                        unit.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(unit));
            opt.nativeUnit = unit;
            opt.currentValText = QString::number(val, 'g', 10);
            opt.category = category;
            out.append(opt);
        };

        for (const auto& v : doc.collection(QStringLiteral("electricMotors"))) {
            const QJsonObject o = v.toObject();
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0) continue;
            const QString nm = QStringLiteral("伺服电机[%1] %2").arg(id).arg(o.value(QStringLiteral("name")).toString());
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("resistance"),       QStringLiteral("电枢电阻 Ra"),      QStringLiteral("Ohm"),         o.value(QStringLiteral("resistance")).toDouble(0.45),       QStringLiteral("电机本体"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("inductanceMh"),     QStringLiteral("电枢电感 La"),      QStringLiteral("mH"),          o.value(QStringLiteral("inductanceMh")).toDouble(3.0),      QStringLiteral("电机本体"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("torqueConstant"),   QStringLiteral("转矩常数 Kt"),      QStringLiteral("N.m/A"),       o.value(QStringLiteral("torqueConstant")).toDouble(0.85),   QStringLiteral("电机本体"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("backEmfConstant"),  QStringLiteral("反电势常数 Ke"),    QStringLiteral("V.s/rad"),     o.value(QStringLiteral("backEmfConstant")).toDouble(0.85),  QStringLiteral("电机本体"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("gearRatio"),        QStringLiteral("内建减速比 i"),     QString(),                     o.value(QStringLiteral("gearRatio")).toDouble(1.0),         QStringLiteral("传动与机械"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("gearEfficiency"),   QStringLiteral("传动效率 eta"),     QString(),                     o.value(QStringLiteral("gearEfficiency")).toDouble(0.96),   QStringLiteral("传动与机械"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("viscousDamping"),   QStringLiteral("轴系粘性阻尼 Bv"),  QStringLiteral("N.mm.s/rad"),  o.value(QStringLiteral("viscousDamping")).toDouble(10.0),   QStringLiteral("传动与机械"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("maxCurrent"),       QStringLiteral("峰值限流 Imax"),    QStringLiteral("A"),           o.value(QStringLiteral("maxCurrent")).toDouble(60.0),       QStringLiteral("伺服驱动与电源"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("busVoltage"),       QStringLiteral("额定母线电压 Vbus"), QStringLiteral("V"),          o.value(QStringLiteral("busVoltage")).toDouble(48.0),       QStringLiteral("伺服驱动与电源"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("kpPosition"),       QStringLiteral("位置环比例 Kp_pos"), QString(),                    o.value(QStringLiteral("kpPosition")).toDouble(8.0),        QStringLiteral("控制器增益"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("kpSpeed"),          QStringLiteral("速度环比例 Kp_spd"), QString(),                    o.value(QStringLiteral("kpSpeed")).toDouble(0.25),          QStringLiteral("控制器增益"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("kiSpeed"),          QStringLiteral("速度环积分 Ki_spd"), QString(),                    o.value(QStringLiteral("kiSpeed")).toDouble(2.5),           QStringLiteral("控制器增益"));
            addOpt(QStringLiteral("electricMotors"), id, nm, QStringLiteral("kpCurrent"),        QStringLiteral("电流环比例 Kp_cur"), QString(),                    o.value(QStringLiteral("kpCurrent")).toDouble(6.0),         QStringLiteral("控制器增益"));
        }

        for (const auto& v : doc.collection(QStringLiteral("inverters"))) {
            const QJsonObject o = v.toObject();
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0) continue;
            const QString nm = QStringLiteral("逆变器[%1] %2").arg(id).arg(o.value(QStringLiteral("name")).toString());
            addOpt(QStringLiteral("inverters"), id, nm, QStringLiteral("nominalBusVoltage"), QStringLiteral("标称母线电压"),    QStringLiteral("V"), o.value(QStringLiteral("nominalBusVoltage")).toDouble(48.0), QStringLiteral("伺服驱动与电源"));
            addOpt(QStringLiteral("inverters"), id, nm, QStringLiteral("maxCurrent"),        QStringLiteral("最大输出电流"),    QStringLiteral("A"), o.value(QStringLiteral("maxCurrent")).toDouble(15.0),        QStringLiteral("伺服驱动与电源"));
            addOpt(QStringLiteral("inverters"), id, nm, QStringLiteral("efficiency"),        QStringLiteral("逆变效率"),        QString(),           o.value(QStringLiteral("efficiency")).toDouble(0.96),        QStringLiteral("伺服驱动与电源"));
            addOpt(QStringLiteral("inverters"), id, nm, QStringLiteral("kpPosition"),        QStringLiteral("位置环比例 Kp_pos"), QString(),         o.value(QStringLiteral("kpPosition")).toDouble(8.0),         QStringLiteral("控制器增益"));
            addOpt(QStringLiteral("inverters"), id, nm, QStringLiteral("kpSpeed"),           QStringLiteral("速度环比例 Kp_spd"), QString(),         o.value(QStringLiteral("kpSpeed")).toDouble(0.15),           QStringLiteral("控制器增益"));
            addOpt(QStringLiteral("inverters"), id, nm, QStringLiteral("kiSpeed"),           QStringLiteral("速度环积分 Ki_spd"), QString(),         o.value(QStringLiteral("kiSpeed")).toDouble(1.2),            QStringLiteral("控制器增益"));
            addOpt(QStringLiteral("inverters"), id, nm, QStringLiteral("kpCurrent"),         QStringLiteral("电流环比例 Kp_cur"), QString(),         o.value(QStringLiteral("kpCurrent")).toDouble(5.0),          QStringLiteral("控制器增益"));
        }

        for (const auto& v : doc.collection(QStringLiteral("powerSupplies"))) {
            const QJsonObject o = v.toObject();
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0) continue;
            const QString nm = QStringLiteral("直流电源[%1] %2").arg(id).arg(o.value(QStringLiteral("name")).toString());
            addOpt(QStringLiteral("powerSupplies"), id, nm, QStringLiteral("nominalVoltage"),     QStringLiteral("母线额定电压 Vdc"), QStringLiteral("V"),   o.value(QStringLiteral("nominalVoltage")).toDouble(48.0),    QStringLiteral("伺服驱动与电源"));
            addOpt(QStringLiteral("powerSupplies"), id, nm, QStringLiteral("internalResistance"), QStringLiteral("电源内阻 Rint"),    QStringLiteral("Ohm"), o.value(QStringLiteral("internalResistance")).toDouble(0.25), QStringLiteral("伺服驱动与电源"));
            addOpt(QStringLiteral("powerSupplies"), id, nm, QStringLiteral("capacitanceMf"),      QStringLiteral("母线稳压电容 Cbus"), QStringLiteral("mF"), o.value(QStringLiteral("capacitanceMf")).toDouble(4.7),      QStringLiteral("伺服驱动与电源"));
            addOpt(QStringLiteral("powerSupplies"), id, nm, QStringLiteral("maxCurrent"),         QStringLiteral("母线限流 Imax"),    QStringLiteral("A"),   o.value(QStringLiteral("maxCurrent")).toDouble(80.0),        QStringLiteral("伺服驱动与电源"));
        }

        for (const char* actCol : {"ehaActuators", "emaActuators"}) {
            const QString col = QString::fromLatin1(actCol);
            const QString prefix = (col == QLatin1String("ehaActuators")) ? QStringLiteral("EHA") : QStringLiteral("EMA");
            for (const auto& v : doc.collection(col)) {
                const QJsonObject o = v.toObject();
                const int id = o.value(QStringLiteral("id")).toInt(-1);
                if (id < 0) continue;
                const QString nm = QStringLiteral("%1[%2] %3").arg(prefix).arg(id).arg(o.value(QStringLiteral("name")).toString());
                addOpt(col, id, nm, QStringLiteral("resistance"),      QStringLiteral("电机相电阻"), QStringLiteral("Ohm"),     o.value(QStringLiteral("resistance")).toDouble(0.35),      QStringLiteral("电机本体"));
                addOpt(col, id, nm, QStringLiteral("torqueConstant"),  QStringLiteral("转矩常数"),   QStringLiteral("N.m/A"),   o.value(QStringLiteral("torqueConstant")).toDouble(0.55),  QStringLiteral("电机本体"));
                addOpt(col, id, nm, QStringLiteral("backEmfConstant"), QStringLiteral("反电势常数"), QStringLiteral("V.s/rad"), o.value(QStringLiteral("backEmfConstant")).toDouble(0.55), QStringLiteral("电机本体"));
                addOpt(col, id, nm, QStringLiteral("busVoltage"),      QStringLiteral("母线电压"),   QStringLiteral("V"),       o.value(QStringLiteral("busVoltage")).toDouble(270.0),     QStringLiteral("伺服驱动与电源"));
                addOpt(col, id, nm, QStringLiteral("kpPosition"),      QStringLiteral("位置环比例"), QString(),                 o.value(QStringLiteral("kpPosition")).toDouble(60.0),      QStringLiteral("控制器增益"));
                addOpt(col, id, nm, QStringLiteral("kpSpeed"),         QStringLiteral("速度环比例"), QString(),                 o.value(QStringLiteral("kpSpeed")).toDouble(0.25),         QStringLiteral("控制器增益"));
                addOpt(col, id, nm, QStringLiteral("kiSpeed"),         QStringLiteral("速度环积分"), QString(),                 o.value(QStringLiteral("kiSpeed")).toDouble(3.0),          QStringLiteral("控制器增益"));
            }
        }

        for (const auto& v : doc.collection(QStringLiteral("controllers"))) {
            const QJsonObject o = v.toObject();
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0) continue;
            const QString nm = QStringLiteral("PID[%1] %2").arg(id).arg(o.value(QStringLiteral("name")).toString());
            addOpt(QStringLiteral("controllers"), id, nm, QStringLiteral("kp"),          QStringLiteral("比例增益 Kp"), QString(), o.value(QStringLiteral("kp")).toDouble(1.0),          QStringLiteral("控制器增益"));
            addOpt(QStringLiteral("controllers"), id, nm, QStringLiteral("ki"),          QStringLiteral("积分增益 Ki"), QString(), o.value(QStringLiteral("ki")).toDouble(0.0),          QStringLiteral("控制器增益"));
            addOpt(QStringLiteral("controllers"), id, nm, QStringLiteral("kd"),          QStringLiteral("微分增益 Kd"), QString(), o.value(QStringLiteral("kd")).toDouble(0.0),          QStringLiteral("控制器增益"));
            addOpt(QStringLiteral("controllers"), id, nm, QStringLiteral("outputLimit"), QStringLiteral("输出限幅"),    QString(), o.value(QStringLiteral("outputLimit")).toDouble(0.0), QStringLiteral("控制器增益"));
        }

        for (const auto& v : doc.collection(QStringLiteral("couplings"))) {
            const QJsonObject o = v.toObject();
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0 || !o.contains(QStringLiteral("ratio"))) continue;
            const QString nm = QStringLiteral("耦合副[%1] %2").arg(id).arg(o.value(QStringLiteral("name")).toString());
            addOpt(QStringLiteral("couplings"), id, nm, QStringLiteral("ratio"), QStringLiteral("传动比"), QString(), o.value(QStringLiteral("ratio")).toDouble(1.0), QStringLiteral("传动与机械"));
        }

        for (const auto& v : doc.collection(QStringLiteral("springs"))) {
            const QJsonObject o = v.toObject();
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0) continue;
            const QString nm = QStringLiteral("弹簧[%1] %2").arg(id).arg(o.value(QStringLiteral("name")).toString());
            addOpt(QStringLiteral("springs"), id, nm, QStringLiteral("stiffness"), QStringLiteral("刚度 K"), QStringLiteral("N/mm"),   o.value(QStringLiteral("stiffness")).toDouble(10.0), QStringLiteral("传动与机械"));
            addOpt(QStringLiteral("springs"), id, nm, QStringLiteral("damping"),   QStringLiteral("阻尼 C"), QStringLiteral("N.s/mm"), o.value(QStringLiteral("damping")).toDouble(0.1),    QStringLiteral("传动与机械"));
        }

        for (const auto& v : doc.collection(QStringLiteral("hydraulicComponents"))) {
            const QJsonObject o = v.toObject();
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0) continue;
            const QString nm = QStringLiteral("液压元件[%1] %2").arg(id).arg(o.value(QStringLiteral("name")).toString());
            if (o.contains(QStringLiteral("ratedFlowLpm")))
                addOpt(QStringLiteral("hydraulicComponents"), id, nm, QStringLiteral("ratedFlowLpm"), QStringLiteral("额定流量"), QStringLiteral("L/min"), o.value(QStringLiteral("ratedFlowLpm")).toDouble(40.0), QStringLiteral("液压与流体"));
            if (o.contains(QStringLiteral("crackingPressureMPa")))
                addOpt(QStringLiteral("hydraulicComponents"), id, nm, QStringLiteral("crackingPressureMPa"), QStringLiteral("开启压力"), QStringLiteral("MPa"), o.value(QStringLiteral("crackingPressureMPa")).toDouble(21.0), QStringLiteral("液压与流体"));
        }

        return out;
    }

    int MotionOneDimModelBridge::autoBindOneDimParametersToDocument(OneDimModelPackage& pkg,
                                                                    const MotionOcc::NativeMotionDocument& doc,
                                                                    bool overwriteExisting)
    {
        const auto targets = availableThreeDimParameterTargets(doc);
        if (targets.isEmpty())
            return 0;

        auto findTarget = [&](const QString& collection, const QString& field) -> QString {
            for (const auto& t : targets) {
                if (t.bindingKey.startsWith(collection + QLatin1Char(':'))
                    && t.bindingKey.endsWith(QLatin1Char('.') + field)) {
                    return t.bindingKey;
                }
            }
            return QString();
        };

        bool hasInverter = !doc.collection(QStringLiteral("inverters")).isEmpty();
        bool hasSupply = !doc.collection(QStringLiteral("powerSupplies")).isEmpty();
        int boundCount = 0;

        for (auto& p : pkg.parameters) {
            if (!overwriteExisting && !p.targetBinding.trimmed().isEmpty()) {
                ++boundCount;
                continue;
            }
            const QString fullTok = normalizeSemanticToken(p.name);
            const QString leafTok = leafSemanticToken(p.name);

            auto matchAny = [&](std::initializer_list<const char*> keys) {
                for (const char* k : keys) {
                    const QString ks = QString::fromLatin1(k);
                    if (leafTok == ks || fullTok == ks || fullTok.endsWith(ks))
                        return true;
                }
                return false;
            };

            QString candidate;
            if (matchAny({"ra", "resistance", "armatureresistance", "phaseresistance", "rmotor"}))
                candidate = findTarget(QStringLiteral("electricMotors"), QStringLiteral("resistance"));
            else if (matchAny({"la", "inductance", "inductancemh", "armatureinductance", "lmotor"}))
                candidate = findTarget(QStringLiteral("electricMotors"), QStringLiteral("inductanceMh"));
            else if (matchAny({"kt", "torqueconstant", "motorconstant"}))
                candidate = findTarget(QStringLiteral("electricMotors"), QStringLiteral("torqueConstant"));
            else if (matchAny({"ke", "backemfconstant", "emfconstant", "kb"}))
                candidate = findTarget(QStringLiteral("electricMotors"), QStringLiteral("backEmfConstant"));
            else if (matchAny({"igear", "gearratio", "motorratio"}))
                candidate = findTarget(QStringLiteral("electricMotors"), QStringLiteral("gearRatio"));
            else if (matchAny({"etagear", "gearefficiency", "meshefficiency"}))
                candidate = findTarget(QStringLiteral("electricMotors"), QStringLiteral("gearEfficiency"));
            else if (matchAny({"bv", "viscousdamping", "rotordamping", "bmotor"}))
                candidate = findTarget(QStringLiteral("electricMotors"), QStringLiteral("viscousDamping"));
            else if (matchAny({"imax", "maxcurrent", "currentlimit", "peakcurrent"}))
                candidate = hasInverter ? findTarget(QStringLiteral("inverters"), QStringLiteral("maxCurrent"))
                                        : findTarget(QStringLiteral("electricMotors"), QStringLiteral("maxCurrent"));
            else if (matchAny({"vbus", "vdc", "busvoltage", "nominalvoltage", "supplyvoltage"}))
                candidate = hasSupply ? findTarget(QStringLiteral("powerSupplies"), QStringLiteral("nominalVoltage"))
                                      : findTarget(QStringLiteral("electricMotors"), QStringLiteral("busVoltage"));
            else if (matchAny({"cbus", "buscapacitance", "capacitancemf", "dccapacitance"}))
                candidate = findTarget(QStringLiteral("powerSupplies"), QStringLiteral("capacitanceMf"));
            else if (matchAny({"rint", "internalresistance", "sourceresistance"}))
                candidate = findTarget(QStringLiteral("powerSupplies"), QStringLiteral("internalResistance"));
            else if (matchAny({"kppos", "kpposition", "poskp"}))
                candidate = hasInverter ? findTarget(QStringLiteral("inverters"), QStringLiteral("kpPosition"))
                                        : findTarget(QStringLiteral("electricMotors"), QStringLiteral("kpPosition"));
            else if (matchAny({"kpspd", "kpspeed", "kpspeedloop", "kpomega", "speedkp"}))
                candidate = hasInverter ? findTarget(QStringLiteral("inverters"), QStringLiteral("kpSpeed"))
                                        : findTarget(QStringLiteral("electricMotors"), QStringLiteral("kpSpeed"));
            else if (matchAny({"kispd", "kispeed", "kispeedloop", "kiomega", "speedki"}))
                candidate = hasInverter ? findTarget(QStringLiteral("inverters"), QStringLiteral("kiSpeed"))
                                        : findTarget(QStringLiteral("electricMotors"), QStringLiteral("kiSpeed"));
            else if (matchAny({"kpcur", "kpcurrent", "currentkp", "kpi"}))
                candidate = hasInverter ? findTarget(QStringLiteral("inverters"), QStringLiteral("kpCurrent"))
                                        : findTarget(QStringLiteral("electricMotors"), QStringLiteral("kpCurrent"));
            else if (matchAny({"kp"}))
                candidate = findTarget(QStringLiteral("controllers"), QStringLiteral("kp"));
            else if (matchAny({"ki"}))
                candidate = findTarget(QStringLiteral("controllers"), QStringLiteral("ki"));
            else if (matchAny({"kd"}))
                candidate = findTarget(QStringLiteral("controllers"), QStringLiteral("kd"));

            if (!candidate.isEmpty()) {
                p.targetBinding = candidate;
                ++boundCount;
            }
        }
        return boundCount;
    }

    void MotionOneDimModelBridge::extractNativeOneDimParametersFromDocument(
        const MotionOcc::NativeMotionDocument& doc,
        OneDimModelPackage& outPkg)
    {
        outPkg = OneDimModelPackage{};
        outPkg.fmiVersion = QStringLiteral("Native-1D");
        outPkg.modelName = QStringLiteral("MxMotion_1D_Mechatronics");
        outPkg.generationTool = QStringLiteral("MxSim.Motion Native 1D Subsystem Extractor");
        outPkg.description = QStringLiteral("三维多体系统内嵌一维机电液子系统参数总表");
        outPkg.autoSyncToSolver = true;

        const auto targets = availableThreeDimParameterTargets(doc);
        for (const auto& t : targets) {
            OneDimParameterItem item;
            item.name = t.bindingKey;
            item.valueType = QStringLiteral("Real");
            item.defaultValue = t.currentValText;
            item.currentValue = t.currentValText;
            item.unit = t.nativeUnit;
            item.category = t.category;
            item.description = t.displayLabel;
            item.targetBinding = t.bindingKey;
            outPkg.parameters.append(item);
        }

        for (const auto& v : doc.collection(QStringLiteral("electricMotors"))) {
            const QJsonObject o = v.toObject();
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            if (id < 0) continue;
            OneDimPortItem cmd;
            cmd.name = QStringLiteral("em%1_cmd").arg(id);
            cmd.causality = QStringLiteral("input");
            cmd.dataType = QStringLiteral("Real");
            cmd.motionBinding = QStringLiteral("electricMotors:%1:Command").arg(id);
            cmd.description = QStringLiteral("%1 控制指令输入").arg(o.value(QStringLiteral("name")).toString());
            outPkg.inputPorts.append(cmd);

            OneDimPortItem trq;
            trq.name = QStringLiteral("em%1_torque").arg(id);
            trq.causality = QStringLiteral("output");
            trq.dataType = QStringLiteral("Real");
            trq.unit = QStringLiteral("N.mm");
            trq.motionBinding = QStringLiteral("electricMotors:%1:Torque").arg(id);
            trq.description = QStringLiteral("%1 电磁驱动力矩输出").arg(o.value(QStringLiteral("name")).toString());
            outPkg.outputPorts.append(trq);
        }
    }

    OneDimModelPackage MotionOneDimModelBridge::loadPackageFromRecord(
        ModelData::mModelData* model,
        MotionModelRecord& rec,
        int electroImportId,
        bool autoParseFileIfEmpty)
    {
        if (model)
            syncRecordToDocument(model, rec);

        OneDimModelPackage pkg;
        const QJsonObject row = rec.extDoc.entity(QStringLiteral("electroImports"), electroImportId);
        const auto* typed = rec.electroImports.getData(electroImportId);

        pkg.autoSyncToSolver = row.value(QStringLiteral("autoSyncToSolver")).toBool(true);
        const QJsonObject meta = row.value(QStringLiteral("fmiMetadata")).toObject();
        pkg.fmiVersion = meta.value(QStringLiteral("fmiVersion")).toString();
        pkg.modelName = meta.value(QStringLiteral("modelName")).toString(typed ? typed->getName() : row.value(QStringLiteral("name")).toString());
        pkg.guid = meta.value(QStringLiteral("guid")).toString();
        pkg.generationTool = meta.value(QStringLiteral("generationTool")).toString();
        pkg.description = meta.value(QStringLiteral("description")).toString();
        pkg.defaultStepSize = meta.value(QStringLiteral("defaultStepSize")).toDouble(0.001);

        for (const auto& v : row.value(QStringLiteral("parameters")).toArray()) {
            const QJsonObject o = v.toObject();
            OneDimParameterItem p;
            p.name = o.value(QStringLiteral("name")).toString();
            if (p.name.isEmpty()) continue;
            p.valueType = o.value(QStringLiteral("valueType")).toString(QStringLiteral("Real"));
            p.defaultValue = o.value(QStringLiteral("defaultValue")).toString(QStringLiteral("0"));
            p.currentValue = o.value(QStringLiteral("currentValue")).toString(p.defaultValue);
            p.unit = o.value(QStringLiteral("unit")).toString();
            p.minValue = o.value(QStringLiteral("minValue")).toString();
            p.maxValue = o.value(QStringLiteral("maxValue")).toString();
            p.category = o.value(QStringLiteral("category")).toString();
            p.description = o.value(QStringLiteral("description")).toString();
            p.valueReference = o.value(QStringLiteral("valueReference")).toString();
            p.targetBinding = o.value(QStringLiteral("targetBinding")).toString();
            if (p.category.isEmpty())
                p.category = classifyParameterCategory(p.name, p.unit, p.description);
            pkg.parameters.append(p);
        }

        const auto loadPortList = [](const QJsonArray& details,
                                     const QVector<QPair<QString, QString>>& fallbackPairs,
                                     const QString& causality) {
            QVector<OneDimPortItem> out;
            if (!details.isEmpty()) {
                for (const auto& v : details) {
                    const QJsonObject o = v.toObject();
                    OneDimPortItem p;
                    p.name = o.value(QStringLiteral("name")).toString();
                    if (p.name.isEmpty()) continue;
                    p.causality = o.value(QStringLiteral("causality")).toString(causality);
                    p.dataType = o.value(QStringLiteral("dataType")).toString(QStringLiteral("Real"));
                    p.unit = o.value(QStringLiteral("unit")).toString();
                    p.motionBinding = o.value(QStringLiteral("motionBinding")).toString();
                    p.description = o.value(QStringLiteral("description")).toString();
                    out.append(p);
                }
            } else {
                for (const auto& pr : fallbackPairs) {
                    if (pr.first.trimmed().isEmpty()) continue;
                    OneDimPortItem p;
                    p.name = pr.first.trimmed();
                    p.causality = causality;
                    p.dataType = QStringLiteral("Real");
                    p.motionBinding = pr.second.trimmed();
                    out.append(p);
                }
            }
            return out;
        };

        const QJsonObject portDetailsObj = row.value(QStringLiteral("portDetails")).toObject();
        pkg.inputPorts = loadPortList(portDetailsObj.value(QStringLiteral("inputs")).toArray(),
                                      typed ? typed->getInputPorts() : QVector<QPair<QString, QString>>{},
                                      QStringLiteral("input"));
        pkg.outputPorts = loadPortList(portDetailsObj.value(QStringLiteral("outputs")).toArray(),
                                       typed ? typed->getOutputPorts() : QVector<QPair<QString, QString>>{},
                                       QStringLiteral("output"));

        if (autoParseFileIfEmpty && pkg.parameters.isEmpty()) {
            const QString rawFile = typed ? typed->getModelFile().trimmed() : row.value(QStringLiteral("modelFile")).toString().trimmed();
            if (!rawFile.isEmpty()) {
                const QString resolved = rec.extDoc.assetPath(rawFile);
                OneDimModelPackage filePkg;
                QString ignoreErr;
                if (parseOneDimModelFile(QFileInfo::exists(resolved) ? resolved : rawFile, filePkg, ignoreErr)) {
                    filePkg.autoSyncToSolver = pkg.autoSyncToSolver;
                    autoBindOneDimParametersToDocument(filePkg, rec.extDoc, false);
                    // 合并 JSON 中可能配置的稀疏 parameterOverrides: {"K_t": 0.095}
                    const QJsonObject sparseOv = row.value(QStringLiteral("parameterOverrides")).toObject();
                    for (auto& fp : filePkg.parameters) {
                        if (sparseOv.contains(fp.name)) {
                            const QJsonValue jv = sparseOv.value(fp.name);
                            fp.currentValue = jv.isString() ? jv.toString() : QString::number(jv.toDouble(), 'g', 12);
                        }
                    }
                    pkg = std::move(filePkg);
                }
            }
        }
        return pkg;
    }

    void MotionOneDimModelBridge::savePackageToRecord(ModelData::mModelData* model,
                                                      MotionModelRecord& rec,
                                                      int electroImportId,
                                                      const OneDimModelPackage& pkg)
    {
        if (auto* typed = rec.electroImports.getData(electroImportId)) {
            QVector<QPair<QString, QString>> inPairs, outPairs;
            for (const auto& p : pkg.inputPorts)
                inPairs.append({p.name, p.motionBinding});
            for (const auto& p : pkg.outputPorts)
                outPairs.append({p.name, p.motionBinding});
            typed->setInputPorts(inPairs);
            typed->setOutputPorts(outPairs);
        }

        QJsonObject portDetailsObj;
        portDetailsObj.insert(QStringLiteral("inputs"), serializePortDetails(pkg.inputPorts));
        portDetailsObj.insert(QStringLiteral("outputs"), serializePortDetails(pkg.outputPorts));

        QJsonObject sparseOverrides;
        for (const auto& p : pkg.parameters) {
            if (p.isOverridden())
                sparseOverrides.insert(p.name, p.currentValue);
        }

        QJsonObject extFields;
        extFields.insert(QStringLiteral("autoSyncToSolver"), pkg.autoSyncToSolver);
        extFields.insert(QStringLiteral("fmiMetadata"), serializePackageMeta(pkg));
        extFields.insert(QStringLiteral("parameters"), serializeParametersArray(pkg.parameters));
        extFields.insert(QStringLiteral("parameterOverrides"), sparseOverrides);
        extFields.insert(QStringLiteral("portDetails"), portDetailsObj);

        if (model) {
            setRecordExtensionFields(model, rec, QStringLiteral("electroImports"), electroImportId, extFields);
        } else {
            QJsonObject data = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
            QJsonArray rows = data.value(QStringLiteral("electroImports")).toArray();
            for (int i = 0; i < rows.size(); ++i) {
                QJsonObject row = rows[i].toObject();
                if (row.value(QStringLiteral("id")).toInt(-1) == electroImportId) {
                    for (auto it = extFields.constBegin(); it != extFields.constEnd(); ++it)
                        row.insert(it.key(), it.value());
                    rows[i] = row;
                    break;
                }
            }
            data.insert(QStringLiteral("electroImports"), rows);
            rec.extDoc.root.insert(QStringLiteral("motionData"), data);
        }
    }

    int MotionOneDimModelBridge::applyOneDimParametersToDocument(MotionOcc::NativeMotionDocument& doc,
                                                                 QStringList* outAppliedLog)
    {
        QJsonObject motionData = doc.root.value(QStringLiteral("motionData")).toObject();
        const QJsonArray imports = motionData.value(QStringLiteral("electroImports")).toArray();
        if (imports.isEmpty())
            return 0;

        int totalApplied = 0;
        for (const auto& iv : imports) {
            const QJsonObject row = iv.toObject();
            if (!row.value(QStringLiteral("enabled")).toBool(true))
                continue;
            if (!row.value(QStringLiteral("autoSyncToSolver")).toBool(true))
                continue;

            OneDimModelPackage pkg;
            for (const auto& pv : row.value(QStringLiteral("parameters")).toArray()) {
                const QJsonObject po = pv.toObject();
                OneDimParameterItem item;
                item.name = po.value(QStringLiteral("name")).toString();
                if (item.name.isEmpty()) continue;
                item.valueType = po.value(QStringLiteral("valueType")).toString(QStringLiteral("Real"));
                item.defaultValue = po.value(QStringLiteral("defaultValue")).toString(QStringLiteral("0"));
                item.currentValue = po.value(QStringLiteral("currentValue")).toString(item.defaultValue);
                item.unit = po.value(QStringLiteral("unit")).toString();
                item.targetBinding = po.value(QStringLiteral("targetBinding")).toString();
                pkg.parameters.append(item);
            }

            if (pkg.parameters.isEmpty()) {
                const QString rawFile = row.value(QStringLiteral("modelFile")).toString().trimmed();
                if (!rawFile.isEmpty()) {
                    const QString resolved = doc.assetPath(rawFile);
                    QString ignoreErr;
                    if (parseOneDimModelFile(QFileInfo::exists(resolved) ? resolved : rawFile, pkg, ignoreErr)) {
                        autoBindOneDimParametersToDocument(pkg, doc, false);
                    }
                }
            } else {
                autoBindOneDimParametersToDocument(pkg, doc, false);
            }

            const QJsonObject sparseOv = row.value(QStringLiteral("parameterOverrides")).toObject();
            for (auto& item : pkg.parameters) {
                if (sparseOv.contains(item.name)) {
                    const QJsonValue jv = sparseOv.value(item.name);
                    item.currentValue = jv.isString() ? jv.toString() : QString::number(jv.toDouble(), 'g', 12);
                }
            }

            for (const auto& item : pkg.parameters) {
                if (item.targetBinding.trimmed().isEmpty())
                    continue;
                QString logLine;
                if (applySingleBindingToMotionData(motionData, item, &logLine)) {
                    ++totalApplied;
                    if (outAppliedLog && !logLine.isEmpty())
                        outAppliedLog->append(logLine);
                }
            }
        }

        if (totalApplied > 0)
            doc.root.insert(QStringLiteral("motionData"), motionData);
        return totalApplied;
    }

    int MotionOneDimModelBridge::writeBackPackageToRecord(ModelData::mModelData* model,
                                                          MotionModelRecord& rec,
                                                          const OneDimModelPackage& pkg,
                                                          QStringList* outAppliedLog)
    {
        if (model)
            syncRecordToDocument(model, rec);

        QJsonObject motionData = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
        int applied = 0;
        for (const auto& item : pkg.parameters) {
            if (item.targetBinding.trimmed().isEmpty())
                continue;
            QString logLine;
            if (applySingleBindingToMotionData(motionData, item, &logLine)) {
                ++applied;
                if (outAppliedLog && !logLine.isEmpty())
                    outAppliedLog->append(logLine);
            }
        }
        if (applied > 0) {
            MotionOcc::NativeMotionDocument updatedDoc = rec.extDoc;
            updatedDoc.root.insert(QStringLiteral("motionData"), motionData);
            if (model)
                loadDocumentIntoRecord(updatedDoc, model, rec);
            else
                rec.extDoc = updatedDoc;
        }
        return applied;
    }

    bool MotionOneDimModelBridge::exportOneDimModelParameters(const OneDimModelPackage& pkg,
                                                              const QString& sourceModelFile,
                                                              const QString& exportPath,
                                                              QString& outError)
    {
        Q_UNUSED(sourceModelFile);
        outError.clear();
        const QString trimmedPath = exportPath.trimmed();
        if (trimmedPath.isEmpty()) {
            outError = QStringLiteral("导出路径不能为空。");
            return false;
        }
        const QString ext = QFileInfo(trimmedPath).suffix().toLower();
        QByteArray payload;

        if (ext == QLatin1String("xml")) {
            payload = generateFmi2ModelDescriptionXml(pkg);
        } else if (ext == QLatin1String("fmu")) {
            const QByteArray xmlBytes = generateFmi2ModelDescriptionXml(pkg);
            payload = buildSingleEntryStoredZip(QStringLiteral("modelDescription.xml"), xmlBytes);
        } else {
            QJsonObject root = serializePackageMeta(pkg);
            root.insert(QStringLiteral("exportTime"), QDateTime::currentDateTime().toString(Qt::ISODate));
            root.insert(QStringLiteral("autoSyncToSolver"), pkg.autoSyncToSolver);
            root.insert(QStringLiteral("overriddenCount"), pkg.overriddenCount());
            root.insert(QStringLiteral("parameters"), serializeParametersArray(pkg.parameters));
            root.insert(QStringLiteral("inputPorts"), serializePortDetails(pkg.inputPorts));
            root.insert(QStringLiteral("outputPorts"), serializePortDetails(pkg.outputPorts));

            QJsonObject overridesOnly;
            for (const auto& p : pkg.parameters) {
                if (p.isOverridden())
                    overridesOnly.insert(p.name, p.currentValue);
            }
            root.insert(QStringLiteral("parameterOverrides"), overridesOnly);
            payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
        }

        QDir().mkpath(QFileInfo(trimmedPath).absolutePath());
        QSaveFile out(trimmedPath);
        if (!out.open(QIODevice::WriteOnly) || out.write(payload) != payload.size() || !out.commit()) {
            outError = QStringLiteral("写出一维模型参数文件失败：%1").arg(out.errorString());
            return false;
        }
        return true;
    }
}
