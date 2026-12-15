#ifndef MOTION_ADM_STATEMENT_EXTENSION_H
#define MOTION_ADM_STATEMENT_EXTENSION_H

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "motion/core/ApiCE.h"

namespace motion {

class MotionSystem;

namespace utils {

// =============================================================================
// 标准 MSC Adams (.adm) 语句块结构化抽象（AdmStatementRecord）
//
// 设计目标：
// 1. 允许同一份标准商业版 MSC Adams .adm 文件（含科学计数法 1.0E+05 / 1.0D-03、
//    角度后缀 30D、引号属性文件路径 'pac2002.tir'、STRING/id 引用、多行逗号续行、
//    带括号内置函数表达式 IMPACT(...) / BISTOP(...) / AKISPL(...)）零修改直读进入 MotionEngine。
// 2. 各技术域新增语句（如 FIELD/、GFORCE/、SPLINE/、TIRE/、SENSOR/、EQUILIBRIUM/、
//    CABLE/、BEARING/ 等）在各自模块 .cpp 内通过 MOTION_REGISTER_ADM_STATEMENT 自注册，
//    无需修改 System.h、ParserAdams.h 或重生成 Flex 词法器。
// =============================================================================

struct MotionApi AdmStatementRecord {
    std::string keyword;          ///< 大写语句关键字（如 "FIELD", "GFORCE", "TIRE", "SENSOR"）
    std::string id;               ///< '/' 后紧跟的实例 ID 或子类型名（如 "101", "GSTIFF"，无则为空）
    int start_line = 0;           ///< 语句在 .adm 文件中的起始行号（1-based，用于精确报错）
    std::string source_dir;       ///< .adm 所在目录（用于解析相对路径属性文件如 .tir / .rdf / .obj）
    double adams_ucf = 1.0;       ///< 来自 UNITS/ 的单位折算因子
    double time_unit_seconds = 1.0;

    std::set<std::string> flags;                       ///< 无 '=' 的独立大写开关标志（如 "IMPACT", "SI2", "CODGEN"）
    std::map<std::string, std::string> raw_attributes; ///< 大写属性名 -> 原始右侧文本（保留引号内大小写与完整括号表达式）
    std::shared_ptr<const std::map<std::string, std::string>> string_table; ///< 同文件 STRING/id 映射表

    /// 返回带关键字、ID 与行号的上下文前缀（用于异常诊断）
    std::string Context() const;

    /// 判断是否包含指定无参开关标志（大小写不敏感）
    bool HasFlag(const std::string& flag) const;

    /// 判断是否包含指定键值属性（大小写不敏感）
    bool HasAttr(const std::string& key) const;

    /// 读取必填字符串属性（自动剥离外层单/双引号）；缺失时抛出 std::invalid_argument
    std::string RequireString(const std::string& key) const;

    /// 读取可选字符串属性（自动剥离外层单/双引号）
    std::string GetStringOr(const std::string& key, const std::string& default_value = "") const;

    /// 解析字符串或同文件 STRING/<id> 引用（例如 Adams Tire 中 STRING/10 + TPF=10）
    std::string ResolveStringOrTable(const std::string& key, const std::string& default_value = "") const;

    /// 解析属性文件路径：先解析字符串或 STRING/<id> 引用，若为相对路径则自动拼接 source_dir
    std::string ResolveFilePath(const std::string& key) const;

    /// 读取必填有限标量（支持科学计数法 1.5E+05、Fortran 双精度指数 1.5D-03）；非法时抛异常
    double RequireScalar(const std::string& key) const;

    /// 读取可选有限标量
    double GetScalarOr(const std::string& key, double default_value) const;

    /// 读取可选角度属性并转为弧度（支持 Adams 角度后缀如 45D / -15.5D，无后缀时按弧度读取）
    double GetAngleRadOr(const std::string& key, double default_rad) const;

    /// 读取逗号或空白分隔的数值列表（如 FIELD 的 36 项 KMATRIX、SPLINE 的 X/Y 数组）
    std::vector<double> GetNumberList(const std::string& key) const;
};

class MotionApi MotionAdmStatementRegistry {
  public:
    using StatementHandler = std::function<void(MotionSystem& sys, const AdmStatementRecord& rec)>;

    struct ExtractResult {
        bool any_intercepted = false;
        std::string residual_adm_text;
        std::vector<AdmStatementRecord> records;
    };

    static MotionAdmStatementRegistry& Instance();

    /// 注册标准 .adm 语句处理器：
    /// - pre_build_handler：在基础容器（PART/MARKER/JOINT）填充完毕后、物理对象构建前执行
    ///   （适合写入 sys.extensions_map、sys.bushings_map、sys.contacts_map、sys.config 等）；
    /// - post_build_handler（可选）：在物理对象与扩展组件全部构建完成后执行
    ///   （适合 SENSOR/、REQUEST/ 等直接绑定已生成的 MotionMarker / MotionLink 句柄）。
    void Register(const std::string& keyword,
                  StatementHandler pre_build_handler,
                  StatementHandler post_build_handler = nullptr);

    void Unregister(const std::string& keyword);

    bool HasHandler(const std::string& keyword) const;

    std::vector<std::string> GetRegisteredKeywords() const;

    /// 从 .adm 文件提取所有已注册扩展语句，并生成供存量词法器安全扫描的剩余文本（保持原始行号）
    ExtractResult ExtractFromFile(const std::string& filename,
                                  double adams_ucf,
                                  double time_unit_seconds) const;

    /// 从内存 .adm 文本提取所有已注册扩展语句（便于单元测试直接构造 .adm 片段）
    ExtractResult ExtractFromText(const std::string& adm_text,
                                  const std::string& source_dir,
                                  double adams_ucf,
                                  double time_unit_seconds) const;

    void DispatchPreBuild(MotionSystem& sys, const std::vector<AdmStatementRecord>& records) const;

    void DispatchPostBuild(MotionSystem& sys, const std::vector<AdmStatementRecord>& records) const;

  private:
    MotionAdmStatementRegistry();

    struct HandlerPair {
        StatementHandler pre_build;
        StatementHandler post_build;
    };
    std::map<std::string, HandlerPair> m_handlers;
};

struct MotionApi MotionAdmStatementAutoRegistrar {
    MotionAdmStatementAutoRegistrar(const char* keyword,
                                    MotionAdmStatementRegistry::StatementHandler pre_fn,
                                    MotionAdmStatementRegistry::StatementHandler post_fn = nullptr) {
        MotionAdmStatementRegistry::Instance().Register(keyword, std::move(pre_fn), std::move(post_fn));
    }
};

#define MOTION_ADM_CONCAT_INNER(a, b) a##b
#define MOTION_ADM_CONCAT(a, b) MOTION_ADM_CONCAT_INNER(a, b)

/// 在各自模块 .cpp 内一行自注册标准 MSC Adams .adm 语句构建前处理器：
/// MOTION_REGISTER_ADM_STATEMENT("FIELD", ParseAdmFieldStatement);
#define MOTION_REGISTER_ADM_STATEMENT(KeywordLiteral, PreBuildFn)                                      \
    static ::motion::utils::MotionAdmStatementAutoRegistrar MOTION_ADM_CONCAT(g_adm_stmt_reg_, __LINE__)( \
        KeywordLiteral, PreBuildFn, nullptr)

/// 在各自模块 .cpp 内自注册带“构建前 + 构建后”双阶段回调的标准 .adm 语句处理器：
/// MOTION_REGISTER_ADM_STATEMENT_EX("SENSOR", ValidateAdmSensor, AttachAdmSensorHook);
#define MOTION_REGISTER_ADM_STATEMENT_EX(KeywordLiteral, PreBuildFn, PostBuildFn)                      \
    static ::motion::utils::MotionAdmStatementAutoRegistrar MOTION_ADM_CONCAT(g_adm_stmt_reg_, __LINE__)( \
        KeywordLiteral, PreBuildFn, PostBuildFn)

}  // namespace utils
}  // namespace motion

#endif  // MOTION_ADM_STATEMENT_EXTENSION_H
