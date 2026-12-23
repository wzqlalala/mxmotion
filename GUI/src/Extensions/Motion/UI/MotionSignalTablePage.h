#pragma once
#include <QWidget>
#include <QJsonObject>
#include <functional>
#include <memory>

namespace MotionOcc {struct NativeMotionDocument;}
namespace MxMotionExt::Migration {
// 编辑工作副本，应用时由导入参数窗口统一提交和清理过期结果。
class SignalTablePage final:public QWidget {
public:
    SignalTablePage(QWidget* owner,MotionOcc::NativeMotionDocument& working,
                    std::function<void()> mark,std::function<void(QString)> notify);
    void bind(const QJsonObject& source);
    bool flush(QJsonObject& source);
private:
    struct Editor;
    std::shared_ptr<Editor> editor;
};
} // namespace MxMotionExt::Migration
