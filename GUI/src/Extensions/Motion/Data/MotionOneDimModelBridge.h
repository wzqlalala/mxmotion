#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionModelStore.h"
#include "NativeMotionDocument.h"

#include <QJsonObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

namespace MotionOcc::ParameterExchange { struct SourcePolicy; }
namespace ModelData { class mModelData; }

namespace MxMotionExt
{
    struct MX_EXT_MOTION_EXPORT OneDimParameterItem
    {
        QString name;
        QString valueType = QStringLiteral("Real"); // Real | Integer | Boolean | String
        QString defaultValue;
        QString currentValue;
        QString unit;
        QString minValue;
        QString maxValue;
        QString category;       // 电机本体 | 伺服驱动与电源 | 控制器增益 | 传动与机械 | 液压与流体 | 其他参数
        QString description;
        QString valueReference;
        QString targetBinding;  // 格式为 collection:id:field，兼容 electricMotors:1.torqueConstant

        bool isOverridden() const;
    };

    struct MX_EXT_MOTION_EXPORT OneDimPortItem
    {
        QString name;
        QString causality;      // input | output
        QString dataType = QStringLiteral("Real");
        QString unit;
        QString motionBinding;  // 绑定的三维多体信号通道或驱动端口
        QString description;
    };

    struct MX_EXT_MOTION_EXPORT OneDimModelPackage
    {
        QString fmiVersion;
        QString modelName;
        QString guid;
        QString generationTool;
        QString description;
        double defaultStepSize = 0.001;
        bool autoSyncToSolver = true;

        QVector<OneDimParameterItem> parameters;
        QVector<OneDimPortItem> inputPorts;
        QVector<OneDimPortItem> outputPorts;

        int overriddenCount() const;
    };

    struct MX_EXT_MOTION_EXPORT ThreeDimParamTargetOption
    {
        QString bindingKey;     // collection:id:field
        QString displayLabel;   // 中文可读标签
        QString nativeUnit;     // 三维内核工程单位
        QString currentValText;
        QString category;
    };

    class MX_EXT_MOTION_EXPORT MotionOneDimModelBridge
    {
    public:
        // 解析外部一维模型文件：支持 FMI 2.0/3.0 .fmu (ZIP内嵌modelDescription.xml)、独立 .xml、.json 参数卡、Simulink .m / .h
        static bool parseOneDimModelFile(const QString& filePath,
                                         OneDimModelPackage& outPkg,
                                         QString& outError);
        static bool parseOneDimModelFile(const QString& filePath,
                                         OneDimModelPackage& outPkg, QString& outError,
                                         MotionOcc::ParameterExchange::SourcePolicy& policy);

        // 从当前三维多体模型的机电液一维子系统（伺服电机、逆变器、直流母线、EHA/EMA、PID、液压元件、齿轮/弹簧）直接提取一维参数总表
        static void extractNativeOneDimParametersFromDocument(const MotionOcc::NativeMotionDocument& doc,
                                                              OneDimModelPackage& outPkg);

        // 枚举当前三维模型中可被一维模型参数映射接管的全部目标字段
        static QVector<ThreeDimParamTargetOption> availableThreeDimParameterTargets(
            const MotionOcc::NativeMotionDocument& doc);

        // 按语义别名与物理量纲自动补全未绑定的一维参数 -> 三维机电参数映射
        static int autoBindOneDimParametersToDocument(OneDimModelPackage& pkg,
                                                      const MotionOcc::NativeMotionDocument& doc,
                                                      bool overwriteExisting = false);

        // 从 MotionModelRecord 的 electroImports[id] 读取/保存完整一维模型包
        static OneDimModelPackage loadPackageFromRecord(ModelData::mModelData* model,
                                                        MotionModelRecord& rec,
                                                        int electroImportId,
                                                        bool autoParseFileIfEmpty = true);

        static void savePackageToRecord(ModelData::mModelData* model,
                                        MotionModelRecord& rec,
                                        int electroImportId,
                                        const OneDimModelPackage& pkg);

        // 以下两种操作均返回写入数量，失败返回 -1，原始数据保持不变。
        static int applyOneDimParametersToDocument(MotionOcc::NativeMotionDocument& doc,
                                                   QStringList* outAppliedLog = nullptr);

        // 将单个一维模型包的参数立即写回三维工程记录（同步更新 extDoc 与类型化管理器）
        static int writeBackPackageToRecord(ModelData::mModelData* model,
                                            MotionModelRecord& rec,
                                            const OneDimModelPackage& pkg,
                                            QStringList* outAppliedLog = nullptr);

        // 导出参数卡或参数说明。压缩格式仅含 modelDescription.xml，不含运行时或原模型二进制。
        static bool exportOneDimModelParameters(const OneDimModelPackage& pkg,
                                                const QString& sourceModelFile,
                                                const QString& exportPath,
                                                QString& outError);

        // 自动推断参数所属学科分类
        static QString classifyParameterCategory(const QString& name,
                                                 const QString& unit,
                                                 const QString& description);
    };
}
