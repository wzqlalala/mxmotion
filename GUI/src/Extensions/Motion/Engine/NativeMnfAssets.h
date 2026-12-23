#pragma once

#include "NativeMotionDocument.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>

namespace MotionOcc {
// 模态附件只在私有临时目录展开。文件名由内容摘要生成，不采纳工程中的路径。
namespace NativeMnfAssets {
constexpr qint64 maxBytes=64*1024*1024;
inline QString fileName(const QByteArray& digest)
{
    return "modal-"+QString::fromLatin1(digest.toHex())+".mnf";
}
inline bool contains(const QJsonObject& root,const QString& reference)
{
    return root.value("modelMigration").toObject().value("modalFiles").toObject().contains(reference);
}
inline bool restore(NativeMotionDocument& doc,QString& error)
{
    const auto data=doc.root.value("modelMigration").toObject().value("modalFiles");
    if (data.isUndefined() && doc.collection("importedMnfBodies").isEmpty()) return true;
    if ((!data.isUndefined() && !data.isObject()) || data.toObject().size()>256) {
        error="工程的模态附件清单无效";return false;
    }
    const auto table=data.toObject();
    QSet<QString> required;
    for (const auto& value:doc.collection("importedMnfBodies")) {
        const auto row=value.toObject();
        const auto file=row.value("mnfFile").toString();
        if (!row.contains("sourceModalDigest")) continue;
        if (file!="modal-"+row.value("sourceModalDigest").toString()+".mnf" || !table.contains(file)) {
            error="柔性体引用的模态附件与导入记录不一致，请重新选择完整工程";return false;
        }
        required.insert(file);
    }
    qint64 total=0;
    for (auto it=table.constBegin();it!=table.constEnd();++it) {
        const auto name=it.key();
        const auto encoded=it.value().toString();
        if (encoded.isEmpty() || encoded.size()>4*((maxBytes-total+2)/3)) {
            error="工程的模态附件为空或合计超过 64 MB";return false;
        }
        const auto payload=QByteArray::fromBase64(encoded.toLatin1());
        total+=payload.size();
        if (payload.isEmpty() || total>maxBytes || fileName(QCryptographicHash::hash(payload,QCryptographicHash::Sha256))!=name ||
            payload.toBase64()!=encoded.toLatin1()) {
            error="模态附件校验失败，请从原始文件重新导入";return false;
        }
        if (!required.contains(name)) continue;
        if (!doc.projectAssetDirectory) doc.projectAssetDirectory=std::make_shared<QTemporaryDir>();
        if (!doc.projectAssetDirectory->isValid()) {
            error="不能为模态附件建立临时目录";return false;
        }
        QFile file(doc.projectAssetDirectory->filePath(name));
        if (doc.projectAssetNames.contains(name)) {
            if (!file.open(QIODevice::ReadOnly) || file.size()!=payload.size() || file.readAll()!=payload) {
                error="工程内存在同名但内容不同的模态附件";return false;
            }
        } else {
            if (!file.open(QIODevice::WriteOnly|QIODevice::NewOnly) || file.write(payload)!=payload.size() || !file.flush()) {
                error="无法保存临时模态文件，请检查可用空间";return false;
            }
            doc.projectAssetNames.insert(name);
        }
    }
    return true;
}
} // namespace NativeMnfAssets
} // namespace MotionOcc
