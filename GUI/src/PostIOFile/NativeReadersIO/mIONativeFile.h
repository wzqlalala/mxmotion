#pragma once
#pragma execution_character_set("utf-8")

#include "miofile_global.h"
#include "mIMxdbFileNewChain.h"

#include <native_readers/result.hpp>

#include <QHash>
#include <QString>
#include <QStringList>
#include <QThread>

#include <memory>

namespace postbridge
{
    class NativeValueSource;
    struct MxPostModel;
}

namespace MIOFile
{

/*
* 商软原生结果导入线程（OP2/ANSYS RST·RTH/LS-DYNA d3plot/H3D/ODB，2026-11
* native 重启的新链形态）。X1 断供前的旧形态（read_result→写 mPostDataBase→
* readVarDatas 摊平发布）随 mPost* 退役删除；本类按 06 断供族 1 的"corpus 会话
* 登记、直迁终态"重建：
*  - 工作线程 read_result 全量读入（Dataset 常驻内存）+ 诊断经 format_diagnostic
*    转输出窗口（0.3.3 口径：diagnostics 优先、warnings 兜底）；
*  - 商软桥（PostSourceBridge：translateNativeModel/translateNativeFrames/
*    NativeValueSource——值列压缩 64ecad4a9 移植在值源构造期完成）产出
*    MxPostModel + 帧元数据 + IValueSource；
*  - PostCorpus 注入值源构造 + 逐帧 setFrameEntry，收尾三登记
*    （storePostBridgeSession/storePostFrameTable/storePostSetStore）——镜像
*    mMxdbThread 601/602 链收尾；集合登记空储（native 源无集合数据，04 盘点）。
* 值面：云图/动画/变形/曲线经 q（findPostCorpusQuery）与帧表登记处消费，
* 本类不再持有任何读取接口。
*/
class MIOFILE_EXPORT mIONativeFile : public QThread
{
    Q_OBJECT
public:
    mIONativeFile(const QString& resultFile, const QString& modelFile,
                  QObject* parent = nullptr);
    ~mIONativeFile() override;

    bool isReadSuccess() const;
    QString getPathName() const;
    // 结果条目名（树/面板查询键；baseName 口径同 mMxdbThread::getModelName）
    QString getModelName() const;

private:
    void run() override;
    bool importNative();

    QString _resultFile;
    QString _modelFile;   // OP2 显式伴随 BDF（空=库自探测：OP2 内嵌几何/同目录 .bdf/.nas）
    QString _modelName;
    bool _ok = false;
};

} // namespace MIOFile
