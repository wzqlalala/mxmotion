#include "mmainwindow_global.h"
#include "mAPIServer.h"

//Qt
#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "mOtherFunction.h"
#include "mPythonAgent.h"

extern "C"
{
    MMAINWINDOW_EXPORT void startSolver()
    {
        getAPISchedulingServer->executeAPIAsync("startSolver", APIServer::APIParams{});
    }

    // 示例用法（Python）：exportPostVariableToText("Displacement", "Magnitude", "D:/output/disp.txt")
    // 参数说明：variableName-变量名，componentName-分量名（如 X/Y/Z/Magnitude），filePath-输出文本文件路径
    MMAINWINDOW_EXPORT void exportPostVariableToText(const char* variableName,
        const char* componentName, const char* filePath)
    {
        QString variableNameStr = QString::fromUtf8(variableName);
        QString componentNameStr = QString::fromUtf8(componentName);
        QString filePathStr = QString::fromUtf8(filePath);

        APIServer::APIParams params;
        params["variableName"] = QStringList{ variableNameStr };
        params["componentName"] = QStringList{ componentNameStr };
        params["filePath"] = QStringList{ filePathStr };

        getAPISchedulingServer->executeAPIAsync("exportPostVariableToText", params);
    }


    MMAINWINDOW_EXPORT void createCube(float x, float y, float z, float length, float width, float height)
    {
        APIServer::APIParams params;
        params.insert("origin", QStringList{ MxFunctions::mNumberToString(x), MxFunctions::mNumberToString(y), MxFunctions::mNumberToString(z) });
        params.insert("size", QStringList{ MxFunctions::mNumberToString(length), MxFunctions::mNumberToString(width), MxFunctions::mNumberToString(height) });
        getAPISchedulingServer->executeAPIAsync("createCube", params);
    }

    MMAINWINDOW_EXPORT void createCylinder(float x, float y, float z, float radius, float height)
    {
        APIServer::APIParams params;
        params.insert("origin", QStringList{ MxFunctions::mNumberToString(x), MxFunctions::mNumberToString(y), MxFunctions::mNumberToString(z) });
        params.insert("radius", QStringList{ MxFunctions::mNumberToString(radius) });
        params.insert("height", QStringList{ MxFunctions::mNumberToString(height) });
        getAPISchedulingServer->executeAPIAsync("createCylinder", params);
    }

    MMAINWINDOW_EXPORT void createSphere(float x, float y, float z, float radius)
    {
        APIServer::APIParams params;
        params.insert("origin", QStringList{ MxFunctions::mNumberToString(x), MxFunctions::mNumberToString(y), MxFunctions::mNumberToString(z) });
        params.insert("radius", QStringList{ MxFunctions::mNumberToString(radius) });
        getAPISchedulingServer->executeAPIAsync("createSphere", params);
    }

    MMAINWINDOW_EXPORT void createCone(float x, float y, float z, float radius, float height)
    {
        APIServer::APIParams params;
        params.insert("origin", QStringList{ MxFunctions::mNumberToString(x), MxFunctions::mNumberToString(y), MxFunctions::mNumberToString(z) });
        params.insert("radius", QStringList{ MxFunctions::mNumberToString(radius) });
        params.insert("height", QStringList{ MxFunctions::mNumberToString(height) });
        getAPISchedulingServer->executeAPIAsync("createCone", params);
    }

    MMAINWINDOW_EXPORT void createTorus(float x, float y, float z, float bigRadius, float smallRadius)
    {
        APIServer::APIParams params;
        params.insert("origin", QStringList{ MxFunctions::mNumberToString(x), MxFunctions::mNumberToString(y), MxFunctions::mNumberToString(z) });
        params.insert("bigRadius", QStringList{ MxFunctions::mNumberToString(bigRadius) });
        params.insert("smallRadius", QStringList{ MxFunctions::mNumberToString(smallRadius) });
        getAPISchedulingServer->executeAPIAsync("createTorus", params);
    }

    MMAINWINDOW_EXPORT void createFrustum(float x, float y, float z, float bottomRadius, float topRadius, float height)
    {
        APIServer::APIParams params;
        params.insert("origin", QStringList{ MxFunctions::mNumberToString(x), MxFunctions::mNumberToString(y), MxFunctions::mNumberToString(z) });
        params.insert("bottomRadius", QStringList{ MxFunctions::mNumberToString(bottomRadius) });
        params.insert("topRadius", QStringList{ MxFunctions::mNumberToString(topRadius) });
        params.insert("height", QStringList{ MxFunctions::mNumberToString(height) });
        getAPISchedulingServer->executeAPIAsync("createFrustum", params);
    }

    MMAINWINDOW_EXPORT void importGeoFile(char* filePath)
    {
        if (filePath == nullptr)
            return;

        /*char* p = filePath;

        while (*p)
        {
            if (*p == '\\')
            {
                *p = '/';
            }

            p++;
        }*/

        QString filePathStr = QString::fromUtf8(filePath);

        APIServer::APIParams params;
        params["filePath"] = QStringList{ filePathStr };

        getAPISchedulingServer->executeAPIAsync("importGeoFile", params);
    }

    MMAINWINDOW_EXPORT void meshGenerate(int dim, int meshType, float meshSize, int meshOrder)
    {
        APIServer::APIParams params;
        params.insert("factor", QStringList{ MxFunctions::mNumberToString(dim), MxFunctions::mNumberToString(meshType), MxFunctions::mNumberToString(meshSize), MxFunctions::mNumberToString(meshOrder) });
        getAPISchedulingServer->executeAPIAsync("meshGenerate", params);
    }

    /** 将 Python 传入的英文逗号分隔 ID 字符串转换为 API 参数列表。 */
    QStringList DecodeDirectModelingIds(const char* encodedIds)
    {
        QStringList result;
        if (encodedIds == nullptr)
           	return result;

        const QStringList values = QString::fromUtf8(encodedIds).split(QLatin1Char(','));
        for (const QString& value : values)
        {
            const QString trimmedValue = value.trimmed();
            if (!trimmedValue.isEmpty())
                result.append(trimmedValue);
        }

        if (result.isEmpty() && QString::fromUtf8(encodedIds).toInt() > 0)
        {
            result.append(QString::fromUtf8(encodedIds));
        }

        return result;
    }

    /** executeAPIJson/executeAPIJsonRet 共用：JSON 对象 → APIParams。
    *  所有值按字符串存储：JSON字符串→单元素QStringList；字符串数组→多元素；数字/布尔一律转字符串。 */
    bool ParseJsonToApiParams(const char* jsonStr, APIServer::APIParams& params, QString& parseError)
    {
        const QByteArray jsonBytes = QByteArray::fromRawData(jsonStr, static_cast<int>(strlen(jsonStr)));
        QJsonParseError parseErrorObj;
        const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &parseErrorObj);
        if (parseErrorObj.error != QJsonParseError::NoError || !doc.isObject())
        {
            parseError = parseErrorObj.errorString();
            return false;
        }
        const QJsonObject obj = doc.object();
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it)
        {
            const QString key = it.key();
            const QJsonValue value = it.value();
            if (value.isArray())
            {
                QStringList list;
                const QJsonArray arr = value.toArray();
                for (const QJsonValue& item : arr)
                {
                    if (item.isString())
                        list.append(item.toString());
                    else if (item.isBool())
                        list.append(item.toBool() ? QStringLiteral("true") : QStringLiteral("false"));
                    else if (item.isDouble())
                        list.append(QString::number(item.toDouble()));
                }
                params.insert(key, list);
            }
            else if (value.isString())
            {
                params.insert(key, QStringList{ value.toString() });
            }
            else if (value.isBool())
            {
                params.insert(key, QStringList{ value.toBool() ? QStringLiteral("true") : QStringLiteral("false") });
            }
            else if (value.isDouble())
            {
                params.insert(key, QStringList{ QString::number(value.toDouble()) });
            }
        }
        return true;
    }

    MMAINWINDOW_EXPORT void directModelingOffsetFace(char* faceIds, float distance)
    {
        APIServer::APIParams params;
        params.insert(QStringLiteral("faceIds"), DecodeDirectModelingIds(faceIds));
        params.insert(QStringLiteral("distance"), QStringList{ MxFunctions::mNumberToString(distance) });

        getAPISchedulingServer->executeAPIAsync(QStringLiteral("directModelingOffsetFace"), params);
    }

    MMAINWINDOW_EXPORT void directModelingReplaceFace(char* sourceFaceIds, char* targetFaceIds, float offset)
    {
        APIServer::APIParams params;
        params.insert(QStringLiteral("sourceFaceIds"), DecodeDirectModelingIds(sourceFaceIds));
        params.insert(QStringLiteral("targetFaceIds"), DecodeDirectModelingIds(targetFaceIds));
        params.insert(QStringLiteral("offset"), QStringList{ MxFunctions::mNumberToString(offset) });

        getAPISchedulingServer->executeAPIAsync(QStringLiteral("directModelingReplaceFace"), params);
    }

    MMAINWINDOW_EXPORT void directModelingRotateFace(int faceId, float angle, int axisEdgeId)
    {
        APIServer::APIParams params;
        params.insert(QStringLiteral("faceId"), QStringList{ QString::number(faceId) });
        params.insert(QStringLiteral("angle"), QStringList{ MxFunctions::mNumberToString(angle) });
        if (axisEdgeId >= 0)
        {
            params.insert(QStringLiteral("axisEdgeId"), QStringList{ QString::number(axisEdgeId) });
        }

        getAPISchedulingServer->executeAPIAsync(QStringLiteral("directModelingRotateFace"), params);
    }

    MMAINWINDOW_EXPORT void directModelingResizeFillet(char* elementId, char* elementType, float radius)
    {
        APIServer::APIParams params;
        params.insert(QStringLiteral("elementIds"), DecodeDirectModelingIds(elementId));
        params.insert(QStringLiteral("elementType"), QStringList{ QString::fromUtf8(elementType) });
        params.insert(QStringLiteral("radius"), QStringList{ MxFunctions::mNumberToString(radius) });

        getAPISchedulingServer->executeAPIAsync(QStringLiteral("directModelingResizeFillet"), params);
    }

    /** 通用JSON入口：Python侧把所有参数组装成JSON字符串传入，这里统一解析成 APIParams 后调对应API。
    * 所有值按字符串存储：JSON字符串→单元素QStringList；字符串数组→多元素；数字/布尔一律转字符串。
    */
    MMAINWINDOW_EXPORT void executeAPIJson(const char* apiKey, const char* jsonStr)
    {
        if (apiKey == nullptr || jsonStr == nullptr)
            return;

        APIServer::APIParams params;
        QString parseError;
        if (!ParseJsonToApiParams(jsonStr, params, parseError))
        {
            qWarning() << "executeAPIJson: JSON parse failed:" << parseError;
            return;
        }

        // 脚本文件批量执行期间改为同步执行：executeAPIAsync 经 QTimer::singleShot 延迟到事件循环，
        // 届时 setScriptFileRunning 已复位，且脚本各命令间失去先后顺序（如 set_master 可能在 create 前执行）
        if (MechPreData::mPythonAgent::getInstance()->isScriptFileRunning())
            getAPISchedulingServer->executeAPI(QString::fromUtf8(apiKey), params);
        else
            getAPISchedulingServer->executeAPIAsync(QString::fromUtf8(apiKey), params);
    }

    /** 通用JSON入口（同步+返回值）：与 executeAPIJson 同参解析，但恒走同步 executeAPI，
    * 把 handler 的 QVariant 返回值与错误信息序列化成 JSON 信封写入静态缓冲返回
    * const char*（Python 侧 ctypes 转 bytes 后须立即解码——下次调用会覆盖缓冲）。
    * 信封：{"success":bool, "error":str(仅失败), "result":<handler返回的JSON解析值或字符串>}。
    * handler 约定返回 JSON 字符串（各 registrar 的 QJsonDocument Compact 串），
    * 能解析则嵌入为 JSON 值，否则按原字符串嵌入。长任务（批量导出等）同步阻塞至完成，
    * handler 内部经 processEvents 泵保持 UI 响应。
    */
    MMAINWINDOW_EXPORT const char* executeAPIJsonRet(const char* apiKey, const char* jsonStr)
    {
        static QByteArray retBuffer;

        retBuffer.clear();
        if (apiKey == nullptr || jsonStr == nullptr)
        {
            QJsonObject envelope;
            envelope.insert("success", false);
            envelope.insert("error", QStringLiteral("null apiKey/jsonStr"));
            retBuffer = QJsonDocument(envelope).toJson(QJsonDocument::Compact);
            return retBuffer.constData();
        }

        APIServer::APIParams params;
        QString parseError;
        if (!ParseJsonToApiParams(jsonStr, params, parseError))
        {
            QJsonObject envelope;
            envelope.insert("success", false);
            envelope.insert("error", QStringLiteral("JSON parse failed: %1").arg(parseError));
            retBuffer = QJsonDocument(envelope).toJson(QJsonDocument::Compact);
            return retBuffer.constData();
        }

        const APIServer::APIExecutionResult ret =
            getAPISchedulingServer->executeAPI(QString::fromUtf8(apiKey), params);

        QJsonObject envelope;
        envelope.insert("success", ret._success);
        if (!ret._errorMessage.isEmpty())
            envelope.insert("error", ret._errorMessage);
        if (ret._result.isValid())
        {
            const QString resultStr = ret._result.toString();
            QJsonParseError resultParseError;
            const QJsonDocument resultDoc = QJsonDocument::fromJson(resultStr.toUtf8(), &resultParseError);
            if (resultParseError.error == QJsonParseError::NoError && resultDoc.isObject())
                envelope.insert("result", resultDoc.object());
            else if (resultParseError.error == QJsonParseError::NoError && resultDoc.isArray())
                envelope.insert("result", resultDoc.array());
            else
                envelope.insert("result", resultStr);
        }
        retBuffer = QJsonDocument(envelope).toJson(QJsonDocument::Compact);
        return retBuffer.constData();
    }

}