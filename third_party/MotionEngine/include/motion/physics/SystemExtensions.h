#ifndef MOTION_SYSTEM_EXTENSIONS_H
#define MOTION_SYSTEM_EXTENSIONS_H

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/core/Vector.h"

namespace motion {

class MotionSystem;

// =============================================================================
// 1. 通用命名标量遥测与结果通道总线（Scalar Channel Bus）
//    供接触碰撞、求解事件、航空油气缓冲支柱/轮胎/卡锁、模态动应力等模块直接输出时程，
//    无需再向 System.h 添加专用结果结构体。
// =============================================================================

struct ScalarChannelSample {
    double time = 0.0;
    double value = 0.0;
};

struct ScalarChannelHistory {
    std::string name;         ///< 通道唯一名称，推荐格式 "Domain.Id.Quantity"（如 "Oleo.Main.stroke_mm"）
    std::string unit;         ///< 明确物理单位（如 "mm", "mN", "MPa", "rad"）
    std::string description;  ///< 物理量说明与符号约定
    std::vector<ScalarChannelSample> data;
};

using ScalarChannelCallback = std::function<double(const MotionSystem& sys, double time)>;

// =============================================================================
// 2. 步进生命周期与变拓扑事件钩子（Step & Variable-Topology Event Hook）
//    供过零事件检测（SENSOR）、起落架上下锁动态启停约束、舱门顺序互锁与状态切换使用。
// =============================================================================

enum class StepEventAction {
    Continue = 0,                   ///< 正常继续后续积分步
    TopologyChangedReassemble = 1,  ///< 钩子内已启停约束/切换拓扑，需立即重算自由度并执行位置闭合与瞬时速度投影
    StopSimulation = 2              ///< 满足终止事件条件，保留当前已接受帧并优雅结束求解
};

class MotionApi MotionStepEventHook {
  public:
    virtual ~MotionStepEventHook() = default;

    /// 钩子名称（用于诊断与异常定位）
    virtual std::string GetName() const { return "StepEventHook"; }

    /// 外部步推进前调用：可根据过零事件预测收紧本次步长 suggested_dt（仅允许缩小正步长，不会放大超过剩余时长）
    virtual void OnBeforeStep(MotionSystem& sys, double time, double& suggested_dt) {
        (void)sys;
        (void)time;
        (void)suggested_dt;
    }

    /// 外部步成功收敛后、RecordStepResults 采样前调用：
    /// 若在钩子中动态启用/禁用了运动副（如起落架到位上锁），返回 TopologyChangedReassemble，
    /// 系统将自动执行 Setup + 位置流形闭合 + 质量矩阵正交速度投影，随后采样真实锁后状态。
    virtual StepEventAction OnAfterAcceptedStep(MotionSystem& sys, double prev_time, double current_time) {
        (void)sys;
        (void)prev_time;
        (void)current_time;
        return StepEventAction::Continue;
    }
};

// =============================================================================
// 3. 自注册扩展组件工厂（Self-Registering Component Factory）
//    新增物理模块在各自源文件内调用 MOTION_REGISTER_EXTENSION 自注册构建器，
//    无需修改 System.h 或 4000+ 行的 ParserAdams.cpp，彻底消除多人协作冲突。
// =============================================================================

struct MotionApi ExtensionComponentSpec {
    std::string id;                                         ///< 组件实例唯一 ID（非空时须与 extensions_map 键值一致）
    std::string type;                                       ///< 注册组件类型名（如 "OLEO_STRUT", "TIRE_FORCE", "LATCH_LOCK"）
    bool enabled = true;                                    ///< false 时跳过构建
    std::vector<std::string> markers;                       ///< 关联 Marker ID 列表（如 {marker_I, marker_J}）
    std::vector<std::string> bodies;                        ///< 关联刚体/柔体 ID 列表
    std::vector<std::string> joints;                        ///< 关联运动副 ID 列表
    std::map<std::string, double> scalar_params;            ///< 标量参数（须使用系统一致单位制，如 mm-kg-s 下力为 mN）
    std::map<std::string, MotionVector<>> vector_params;    ///< 向量参数（如初始全局轴向或安装偏置）
    std::map<std::string, std::string> string_params;       ///< 字符串或函数表达式参数
    std::map<std::string, std::vector<double>> table_params; ///< 查表参数（如压缩行程-油孔面积表）

    /// 读取必填有限标量参数；缺失或为 NaN/Inf 时抛出带组件上下文的 std::invalid_argument
    double RequireScalar(const std::string& key) const;

    /// 读取可选有限标量参数；缺失时返回默认值，若存在但为 NaN/Inf 则抛出异常
    double GetScalarOr(const std::string& key, double default_value) const;

    /// 读取必填三维向量参数；缺失或含非有限分量时抛出 std::invalid_argument
    MotionVector<> RequireVector(const std::string& key) const;

    /// 读取可选三维向量参数
    MotionVector<> GetVectorOr(const std::string& key, const MotionVector<>& default_value) const;

    /// 读取可选字符串参数
    std::string GetStringOr(const std::string& key, const std::string& default_value = "") const;

    /// 读取可选查表参数
    const std::vector<double>* FindTable(const std::string& key) const;
};

class MotionApi MotionExtensionRegistry {
  public:
    using BuilderFunc = std::function<void(MotionSystem& sys, const ExtensionComponentSpec& spec)>;

    static MotionExtensionRegistry& Instance();

    /// 注册或覆盖指定类型名的组件构建函数（type_name 不能为空）
    void Register(const std::string& type_name, BuilderFunc builder);

    /// 移除指定类型名的构建函数（主要用于测试清理）
    void Unregister(const std::string& type_name);

    bool HasBuilder(const std::string& type_name) const;

    std::vector<std::string> GetRegisteredTypes() const;

    /// 遍历 sys.extensions_map 构建所有启用的扩展组件（由 MotionParserAdams::Parse 末尾自动调用）
    void BuildAll(MotionSystem& sys) const;

  private:
    MotionExtensionRegistry() = default;
    std::map<std::string, BuilderFunc> m_builders;
};

struct MotionApi MotionExtensionAutoRegistrar {
    MotionExtensionAutoRegistrar(const char* type_name, MotionExtensionRegistry::BuilderFunc builder) {
        MotionExtensionRegistry::Instance().Register(type_name, std::move(builder));
    }
};

#define MOTION_DETAIL_CONCAT_INNER(a, b) a##b
#define MOTION_DETAIL_CONCAT(a, b) MOTION_DETAIL_CONCAT_INNER(a, b)

/// 在模块 .cpp 匿名命名空间内一行完成扩展组件自注册：
/// MOTION_REGISTER_EXTENSION("OLEO_STRUT", BuildOleoStrut);
#define MOTION_REGISTER_EXTENSION(TypeNameLiteral, BuilderFn)                                    \
    static ::motion::MotionExtensionAutoRegistrar MOTION_DETAIL_CONCAT(g_motion_ext_reg_, __LINE__)( \
        TypeNameLiteral, BuilderFn)

}  // namespace motion

#endif  // MOTION_SYSTEM_EXTENSIONS_H
