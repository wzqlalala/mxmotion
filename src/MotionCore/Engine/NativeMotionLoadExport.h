#pragma once

#include "MotionBaseCompat.h"
#include "RigidMotion.h"
#include <QJsonObject>
#include <QStringList>

namespace MotionOcc {

struct NativeLoadSource {
    QString collection;
    int id = -1;
    // 0 表示首、尾端。正数为原始路径中的夹具或滑轮编号，从 1 起。
    int station = 0;
};
enum class NativeLoadEnd { I, J };
enum class NativeLoadFrames { Maximum, Specified, All };
enum class NativeLoadPeak { Auto, Force, Moment };
enum class NativeLoadFormat { Csv, NastranBdf, AbaqusInp, AnsysCdb, MxSimMx, BulkInclude };

struct NativeLoadExportOptions {
    QString name = QStringLiteral("LoadCase_1");
    NativeLoadEnd end = NativeLoadEnd::I;
    NativeLoadFrames frames = NativeLoadFrames::Maximum;
    NativeLoadFormat format = NativeLoadFormat::Csv;
    std::size_t frameIndex = 0;
    int nodeId = 0; // Positive FEM grid ID required for BDF.
    double scale = 1;
    std::array<bool,6> components{{true,true,true,true,true,true}};
    // If an actual target point is supplied, transfer the moment with r x F.
    // Otherwise moments are about the selected end's marker, stated in output.
    bool useTargetPoint = false;
    Vector3d targetPointMm{};
    // -1: explicit fixed global point, preserving the original API.
    // >=0: point is initial CAD world coordinates on this rigid body; every
    // accepted frame transforms it with the body's actual pose and initial COM.
    // Flexible-node mapping is a separate capability and must not be inferred
    // from an interface rigid-body pose.
    int targetBodyId = -1;
    // 自动方式优先已选的力分量。多源同时提取参考源的同一帧，不拼接异时极值。
    NativeLoadPeak peak = NativeLoadPeak::Auto;
    std::size_t peakSource = 0;
};

struct NativeLoadRequest {
    NativeLoadSource source;
    NativeLoadEnd end = NativeLoadEnd::I;
    int nodeId = 0;
};

struct NativeLoadChoice {
    NativeLoadSource source;
    QString type, name, endI, endJ, unavailable;
};

struct NativeLoadSample {
    double seconds = 0;
    Vector3d pointMm{}, forceN{}, torqueNmm{};
};

// 对指定帧和峰值，预览与写出共用筛选。全帧预览显示其中一个时刻，不抽稀实际输出。
struct NativeLoadPreview {
    std::vector<std::size_t> frames;
    // 每个请求仅返回所预览时刻的一组分量。
    std::vector<NativeLoadSample> samples;
    std::size_t frameIndex=0;
    NativeLoadPeak peak=NativeLoadPeak::Auto;
};

MX_EXT_MOTION_EXPORT std::vector<NativeLoadChoice> nativeLoadChoices(
                      const NativeMotionInput& input,const RigidResult& result);
MX_EXT_MOTION_EXPORT bool previewNativeLoadBatch(const NativeMotionInput& input,const RigidResult& result,
                      const std::vector<NativeLoadRequest>& requests,const NativeLoadExportOptions& options,
                      NativeLoadPreview& preview,QString& error);
MX_EXT_MOTION_EXPORT bool exportNativeLoadBatch(const QString& path,const NativeMotionInput& input,
                      const RigidResult& result,const std::vector<NativeLoadRequest>& requests,
                      const NativeLoadExportOptions& options,QString& error);

// 作用在所选端的全局载荷，力矩相对于该端的实际作用点。
// 保留原始反力通道及旧的单源接口。
MX_EXT_MOTION_EXPORT bool nativeLoadSeries(const NativeMotionInput& input, const RigidResult& result,
                      const NativeLoadSource& source, NativeLoadEnd end,
                      std::vector<NativeLoadSample>& samples, QString& error);
MX_EXT_MOTION_EXPORT bool exportNativeLoads(const QString& path, const NativeMotionInput& input,
                       const RigidResult& result, const NativeLoadSource& source,
                       const NativeLoadExportOptions& options, QString& error);

// 工况文件只对应一个分析构件。面名来自接收结构模型，不能用几何序号代替。
struct NativeCaseTarget {
    int jointId=-1;
    QStringList surfaces;
};
struct NativeCaseMapping {
    NativeLoadFormat format=NativeLoadFormat::MxSimMx;
    int firstNode=900001;
    std::vector<NativeCaseTarget> targets;
};

MX_EXT_MOTION_EXPORT bool validateNativeCaseDocument(const QJsonObject& document,QString& error);
// 校核文档并将各帧的力矩统一到初始铰点。失败时保留原文档。
MX_EXT_MOTION_EXPORT bool normalizeNativeCaseDocument(QJsonObject& document,QString& error);
MX_EXT_MOTION_EXPORT bool saveNativeCaseDocument(const QString& path,const QJsonObject& document,QString& error);
MX_EXT_MOTION_EXPORT bool exportNativeCaseDocument(const QString& path,const QJsonObject& document,
                         const NativeCaseMapping& mapping,QString& error);

struct NativeLoadCaseOptions {
    int analysisBodyId = -1;
    std::vector<int> jointIds;
    int peaksPerSignal = 4;
    double mergeTolerance = 1e-9; // Seconds; merged frame uses all loads at one time.
    bool synchronized = false;
    // 增加区间边界与平台峰值，兼容旧脚本的严格内部极值模式。
    bool includeBoundaryPeaks = false;
};

// 在构件首帧坐标中筛选各分量极值与模值峰顶。同步模式对同一原始时刻的所有已选铰点取值。
MX_EXT_MOTION_EXPORT bool buildNativeLoadCases(const NativeMotionInput& input, const RigidResult& result,
                          const NativeLoadCaseOptions& options, QJsonObject& output, QString& error);
MX_EXT_MOTION_EXPORT bool exportNativeLoadCases(const QString& path, const NativeMotionInput& input,
                           const RigidResult& result, const NativeLoadCaseOptions& options, QString& error);

// 直接按迈曦结构求解器 (.mx) 关键字规范导出连杆极值特征静力工况（含 *subcase、linearstatic inrel=-2 惯性释放、铰点参考 *node 与 *nodalload）
MX_EXT_MOTION_EXPORT bool exportNativeLoadCasesMx(const QString& path, const NativeMotionInput& input,
                             const RigidResult& result, const NativeLoadCaseOptions& options,
                             int baseRefNodeId, QString& error);

} // namespace MotionOcc
