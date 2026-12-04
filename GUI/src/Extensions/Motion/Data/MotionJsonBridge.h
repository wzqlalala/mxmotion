#pragma once
#pragma execution_character_set("utf-8")

#include "MotionModelStore.h"
#include "mMaterialManager.h"
#include "mMaterialBase.h"

#include <QJsonObject>
#include <QString>

namespace MxMotionExt
{
    MX_EXT_MOTION_EXPORT std::shared_ptr<MaterialData::mMaterialBase> readBaseMaterial(const QJsonObject& object, int id);
    MX_EXT_MOTION_EXPORT QJsonObject writeBaseMaterial(MaterialData::mMaterialBase& material);

    MX_EXT_MOTION_EXPORT QJsonValue applyJsonFieldChanges(const QJsonValue& before, const QJsonValue& after, const QJsonValue& original);

    // 将 17 个多体管理器 + 材料管理器增量同步到 rec.extDoc.root["motionData"]，保留机电液/体驱动/MNF 等扩展集合与扩展属性
    MX_EXT_MOTION_EXPORT void syncRecordToDocument(ModelData::mModelData* model, MotionModelRecord& rec);

    // 从 NativeMotionDocument（例如导入 .motion.json 或恢复工程）加载到 rec 与材料管理器
    MX_EXT_MOTION_EXPORT bool loadDocumentIntoRecord(const MotionOcc::NativeMotionDocument& doc,
                                ModelData::mModelData* model,
                                MotionModelRecord& rec,
                                QString* outWarning = nullptr);

    // 针对底层几何/装配树升级导致部件 ID 偏移或部件名变为层级路径（如 Asm/Sub/Part）的场景，
    // 按“精确名 -> 装配树叶节点名 -> 几何体积+质心不变量指纹”自动校验并修复刚体部件绑定
    MX_EXT_MOTION_EXPORT bool reconcileAssemblyPartBindings(ModelData::mModelData* model,
                                                            MotionModelRecord& rec);

    // 更新单个实体的扩展 JSON 字段（如静力平衡参数、斜齿轮角度、解析接触、执行器限幅、独立接口分组等）
    MX_EXT_MOTION_EXPORT void setRecordExtensionFields(ModelData::mModelData* model,
                                  MotionModelRecord& rec,
                                  const QString& collection,
                                  int id,
                                  const QJsonObject& fields);

    MX_EXT_MOTION_EXPORT int nextExtendedEntityId(const MotionOcc::NativeMotionDocument& doc, const QString& collection);

    MX_EXT_MOTION_EXPORT void upsertExtendedEntity(ModelData::mModelData* model,
                              MotionModelRecord& rec,
                              const QString& collection,
                              const QJsonObject& row);

    MX_EXT_MOTION_EXPORT void removeExtendedEntity(ModelData::mModelData* model,
                              MotionModelRecord& rec,
                              const QString& collection,
                              int id);

    MX_EXT_MOTION_EXPORT void setDocumentObjectField(ModelData::mModelData* model,
                                MotionModelRecord& rec,
                                const QString& topKey,
                                const QJsonObject& value);
}
