#pragma once

//面板贡献量数据模型（NVH 工具集面板数据层，design D6）：读 Nastran $PANEL
//PARTICIPATION FACTORS pch（PchReader ResultType::PanelParticipationFactors 块），
//聚合 工况→结果类型→响应点→分量→[频率] 索引；贡献行键=面板名（QString），面板块
//面板行即全量（无 EIGEN 表、无补零口径）。查询接口对齐 ModalContributionModel 同名
//函数语义（返回类型键为 QString）；本格式 GRIDID/COMPONENT 行无分量段（块 component
//恒空串），components() 固定返回空。部分和/差值/总响应合成数学经
//mPostNVHContributionSeries.h 共享模板（QString 实例化），勿复制实现。纯数据无 GUI
//依赖（可单测）。
//读文件路径窄字节须 toLocal8Bit（中文 Windows 坑，同 ModalContributionModel 契约）。

#include <complex>
#include <cstddef>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QString>

#include "mpostwindow_global.h"
#include "mPostNVHContributionSeries.h"

namespace PchReader {
class PchFile;
struct PchResultBlock;
}

namespace PostWindow {

//PostWindow DLL 导出：单测与面板 UI 消费本模型（照 ModalContributionModel 模式）
class MPOSTWINDOW_EXPORT PanelContributionModel
{
public:
    PanelContributionModel() = default;

    //一次读全文件并聚合；失败返回 false 且 *errorMessage（非空时）给出原因。
    //filePath 为窄字节，须为本地 8 位编码（Windows ACP / Linux locale）——Qt 侧以
    //toLocal8Bit 转换（toStdString 的 UTF-8 字节在中文 Windows 打不开中文路径）
    bool loadFromFile(const std::string& filePath, std::string* errorMessage = nullptr);
    bool loadFromStream(std::istream& input, std::string* errorMessage = nullptr);

    bool isLoaded() const { return file_ != nullptr; }

    //已加载文件只读句柄（未加载返回空；加载成功后恒非空）
    std::shared_ptr<const PchReader::PchFile> file() const { return file_; }

    //结果集固定名：$PANEL 文件单一集合（面板侧值；模态侧同槽固定 "Structure Mode"）
    static std::string resultSetName() { return "Panels"; }

    //—— 级联选项集（加载结果页签）——

    std::vector<int> subcaseIds() const;
    //Subcase 全名（$TITLE，供表头行 1；未命中/无标题返回空）
    std::string subcaseTitle(int subcaseId) const;
    //结果类型名 = 面板块 $ITEM 类型名（去 "(REAL/IMAG)" 尾注，如 "MODAL DISPLACEMENT"）
    std::vector<std::string> resultTypeNames(int subcaseId) const;
    std::vector<int> responsePointIds(int subcaseId, const std::string& resultTypeName) const;
    //本格式无分量段：恒返回空（索引以空串分量占位保持骨架形态复用）
    std::vector<std::string> components(int subcaseId, const std::string& resultTypeName,
                                        int gridId) const;

    //—— 频率维度（升序去重）——

    std::vector<double> frequencies(int subcaseId, const std::string& resultTypeName,
                                    int gridId, const std::string& component) const;

    //—— 单频点数据 ——
    struct PointData
    {
        double frequency = 0.0;
        //总响应复数：TOTAL RESPONSE 幅值+相位合成；块缺该行时按面板行求和合成
        std::complex<double> totalResponse {};
        //面板行全集（面板块面板行即全量，无补零），键=面板名
        std::map<QString, std::complex<double>> panelContributions;
    };
    std::optional<PointData> pointData(int subcaseId, const std::string& resultTypeName,
                                       int gridId, const std::string& component,
                                       double frequency) const;

    //—— 频率范围序列（[frequencyMin, frequencyMax] 闭区间）——
    //载体=共享模板 QString 实例化（design D6）；modes 键=面板名
    using ResponseSeries = ContributionSeries<QString>;
    std::optional<ResponseSeries> responseSeries(int subcaseId, const std::string& resultTypeName,
                                                 int gridId, const std::string& component,
                                                 double frequencyMin, double frequencyMax) const;

    //—— 数学（全部委托共享模板，QString 实例化；勿复制实现）——

    //总响应合成：TOTAL RESPONSE 幅值+相位→复数；缺行按面板行求和合成
    static std::complex<double> totalResponseOf(const PchReader::PchResultBlock& block,
        const std::map<QString, std::complex<double>>& panels);

    //部分和：ratiosPercent=面板名→% To Exclude（0~100）；exclude 语义同模态侧
    static std::vector<std::complex<double>> partialSumSeries(const ResponseSeries& series,
        const std::map<QString, double>& ratiosPercent, bool exclude);
    //diff = total − partialSum（与 partialSum 等长；空序列返回空）
    static std::vector<std::complex<double>> differenceSeries(const ResponseSeries& series,
        const std::vector<std::complex<double>>& partialSum);

private:
    //一个（工况,结果类型,响应点,分量）的全部频率块（形态复用模态侧骨架）
    struct ComponentSeries
    {
        std::string itemTypeName;
        std::vector<double> frequencies;
        std::vector<std::size_t> blockIndices;
    };
    //索引：subcaseId → 结果类型名 → gridId → component → ComponentSeries
    using GridIndex = std::map<int, std::map<std::string, ComponentSeries>>;
    std::map<int, std::map<std::string, GridIndex>> index_;
    std::shared_ptr<const PchReader::PchFile> file_;

    const ComponentSeries* findSeries(int subcaseId, const std::string& resultTypeName,
                                      int gridId, const std::string& component) const;
};

} // namespace PostWindow