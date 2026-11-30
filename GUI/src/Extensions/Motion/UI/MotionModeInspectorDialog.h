#pragma once
#pragma execution_character_set("utf-8")

#include "MotionModelStore.h"
#include "RigidMotion.h"

#include <QString>
#include <functional>
#include <vector>

class QDialog;
class QWidget;

namespace MxMotionExt
{
    // 打开真实模态振型检查器（支持自动柔性体固定接口模态 / 自由体模态及外部 MNF 模态三维云图回放与 CSV 导出）
    MX_EXT_MOTION_EXPORT QDialog* openMotionModeInspector(QWidget* parent,
                                     const MotionOcc::NativeMotionDocument& document,
                                     const std::vector<MotionOcc::RigidFlexResult>& results,
                                     const QString& importedTitle = {},
                                     std::function<void()> onBindMnf = {});

    // 对指定自动柔性体实时计算真实特征值/振型并打开模态检查器
    MX_EXT_MOTION_EXPORT void inspectAutoFlexModesInteractive(QWidget* parent, int flexId = -1);

    // 交互式导入外部 .mnf 模态中性文件并绑定运动体与运动副接口节点
    MX_EXT_MOTION_EXPORT void importAndBindMnfInteractive(QWidget* parent, const QString& requestedPath = {}, int existingBindingId = -1);

    // “点谁就用谁”同一运动体上的自动柔性体与外部 MNF 自动互斥切换
    MX_EXT_MOTION_EXPORT void enforceBodyFlexMutualExclusion(ModelData::mModelData* model,
                                                             MotionModelRecord& rec,
                                                             int targetBodyId,
                                                             bool useImportedMnf,
                                                             int activeEntityId = -1);

    // 结构求解器导出 .mnf 完成后一键挂载为引用 MNF 柔性体并自动停用原自动柔性体
    MX_EXT_MOTION_EXPORT int activateExportedMnfForBody(ModelData::mModelData* model,
                                                        int targetBodyId,
                                                        const QString& mnfPath,
                                                        double modalDampingRatio = 0.02,
                                                        const QString& preferredName = {},
                                                        QString* outError = nullptr);

    int activateExportedMnfWithDamping(ModelData::mModelData* model, int targetBodyId,
                                      const QString& mnfPath, const QJsonObject& damping,
                                      const QString& preferredName, QString* outError,
                                      const QJsonObject& exportedBindings = {},
                                      const MotionOcc::RigidFlexResult* preParsedPreview = nullptr,
                                      const QByteArray* preloadedMnfBytes = nullptr);

    // 解析 MNF 资产磁盘路径（支持相对资产路径及 .mxmotion 内嵌二进制资产按需释放恢复）
    MX_EXT_MOTION_EXPORT QString resolveMnfAssetOnDisk(MotionModelRecord& rec, const QString& rawRef);
}
