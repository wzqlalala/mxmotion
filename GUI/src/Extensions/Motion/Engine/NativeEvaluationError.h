#pragma once
#include <QString>
#include <stdexcept>

namespace MotionOcc {
// 物理量求值失败时保留稳定对象标识。名称仅供显示，不用于定位或关联历史。
struct NativeEvaluationError:std::runtime_error {
    QString collection;
    int id;
    NativeEvaluationError(QString key,int objectId,const QString& text)
        :std::runtime_error(text.toStdString()),collection(std::move(key)),id(objectId) {}
};

// 几何验收失败需要指明约束对象。只有能证明刚性锁止时才可跳过缩步复验。
struct NativeConstraintError:NativeEvaluationError {
    bool locked;
    NativeConstraintError(QString key,int objectId,const QString& text,bool rigidLock=false)
        :NativeEvaluationError(std::move(key),objectId,text),locked(rigidLock) {}
};
}
