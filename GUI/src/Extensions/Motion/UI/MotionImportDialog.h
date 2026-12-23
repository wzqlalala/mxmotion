#pragma once
#include <QString>
class QWidget;
namespace ModelData {class mModelData;}
namespace MotionOcc {struct NativeMotionDocument;}

namespace MxMotionExt::Migration {
// 在空模型或新模型中提交，取消不进入编辑历史。
struct Preview;
struct PreparedSolids;
QString reopenMigratedModel(ModelData::mModelData* original,const MotionOcc::NativeMotionDocument& document,
                            const QString& path,const PreparedSolids& ready);
bool editImportedDesign(QWidget* parent,int firstTable=-1);
bool reviewImportedRevision(QWidget* parent,ModelData::mModelData* model,const Preview& preview);
QString importAsVariant(ModelData::mModelData* original,const Preview& result);
bool importExternalModel(QWidget* parent,const QString& initial={});
}
