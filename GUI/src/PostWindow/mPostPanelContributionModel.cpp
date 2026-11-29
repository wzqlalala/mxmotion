//-----------------------------------------------------------------------------
// mPostPanelContributionModel —— 面板贡献量数据模型实现
//
// 解析经 Basic/PchReader 结构化读取：$PANEL PARTICIPATION FACTORS 块→
// ResultType::PanelParticipationFactors，面板行 panelRecords{name,real,imag}；
// GRIDID/COMPONENT 行无 '/'（单整数）→ block.pointId=gridId、component 恒空串。
// 聚合骨架复用模态侧形态（subcase→ITEM 名→gridId→component→频率块序列），贡献行
// 键=面板名（QString）；面板块面板行即全量（无 EIGEN 表、无补零口径）。数学全部
// 委托 mPostNVHContributionSeries.h 共享模板（QString 实例化），勿复制实现。
//-----------------------------------------------------------------------------
#include "mPostPanelContributionModel.h"

#include "pch/PchReader.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace PostWindow {

namespace {

constexpr double kFreqEps = 1e-9;   //频率命中容差（绝对），同模态侧

//块面板行→面板名→复数参与量（面板行即全量，无补零；名称按 UTF-8 转 QString，
//样例面板名均为 ASCII）
std::map<QString, std::complex<double>> panelValuesOf(const PchReader::PchResultBlock& block)
{
    std::map<QString, std::complex<double>> out;
    for (const auto& record : block.panelRecords) {
        out[QString::fromStdString(record.name)] = { record.real, record.imag };
    }
    return out;
}

} // namespace

bool PanelContributionModel::loadFromFile(const std::string& filePath, std::string* errorMessage)
{
    //窄字节路径契约 = 本地 8 位编码（Windows ACP / Linux locale），Qt 侧经 toLocal8Bit
    //转换后传入；先验 is_open（同 ModalContributionModel，防空流误导报错）
    std::ifstream input(filePath);
    if (!input.is_open()) {
        if (errorMessage) {
            *errorMessage = "cannot open file '" + filePath + "'";
        }
        return false;
    }
    std::string local;
    const bool ok = loadFromStream(input, &local);
    if (!ok && errorMessage) {
        *errorMessage = "cannot load '" + filePath + "': " + local;
    }
    return ok;
}

bool PanelContributionModel::loadFromStream(std::istream& input, std::string* errorMessage)
{
    index_.clear();
    file_ = nullptr;
    try {
        const PchReader::PchReader reader;
        auto file = std::make_shared<const PchReader::PchFile>(reader.read(input));
        if (file->blocks.empty()) {
            if (errorMessage) {
                *errorMessage = "no $PANEL PARTICIPATION FACTORS blocks found (not a PANEL pch file?)";
            }
            return false;
        }
        //可用块判据（对齐模态侧 hasUsableBlock 形态）：blocks 非空≠可用——须至少含
        //一个 PanelParticipationFactors 块才算本面板的合法贡献量结果（EIGEN 表块、
        //其他类型块不作数）
        bool hasUsableBlock = false;
        for (const auto& block : file->blocks) {
            if (block.resultType != PchReader::ResultType::PanelParticipationFactors) {
                continue;
            }
            hasUsableBlock = true;
            const auto name = itemTypeNameOf(block);
            auto& series = index_[block.subcaseId][name][block.pointId][block.component];
            series.itemTypeName = name;
            series.frequencies.push_back(block.abscissa.value_or(0.0));
            series.blockIndices.push_back(&block - file->blocks.data());
        }
        if (!hasUsableBlock) {
            index_.clear();
            file_ = nullptr;
            if (errorMessage) {
                *errorMessage = "no $PANEL PARTICIPATION FACTORS blocks found (not a PANEL pch file?)";
            }
            return false;
        }
        file_ = std::move(file);
        return true;
    } catch (const std::exception& e) {
        index_.clear();
        file_ = nullptr;
        if (errorMessage) {
            *errorMessage = e.what();
        }
        return false;
    }
}

std::vector<int> PanelContributionModel::subcaseIds() const
{
    std::vector<int> out;
    for (const auto& [subcase, gridIndex] : index_) {
        out.push_back(subcase);
    }
    return out;
}

std::string PanelContributionModel::subcaseTitle(int subcaseId) const
{
    if (!file_) {
        return {};
    }
    for (const auto& block : file_->blocks) {
        if (block.subcaseId != subcaseId) {
            continue;
        }
        if (!block.title.empty()) {
            return block.title;
        }
        if (!block.subtitle.empty()) {
            return block.subtitle;
        }
        return {};
    }
    return {};
}

std::vector<std::string> PanelContributionModel::resultTypeNames(int subcaseId) const
{
    const auto it = index_.find(subcaseId);
    if (it == index_.end()) {
        return {};
    }
    std::vector<std::string> out;
    for (const auto& [name, gridIndex] : it->second) {
        out.push_back(name);
    }
    return out;
}

std::vector<int> PanelContributionModel::responsePointIds(int subcaseId,
                                                          const std::string& resultTypeName) const
{
    const auto it = index_.find(subcaseId);
    if (it == index_.end()) {
        return {};
    }
    const auto typeIt = it->second.find(resultTypeName);
    if (typeIt == it->second.end()) {
        return {};
    }
    std::vector<int> out;
    for (const auto& [pointId, comps] : typeIt->second) {
        out.push_back(pointId);
    }
    return out;
}

std::vector<std::string> PanelContributionModel::components(int subcaseId,
                                                            const std::string& resultTypeName,
                                                            int gridId) const
{
    //本格式无分量段：恒返回空（索引存在时也不列出空串占位键）
    return {};
}

std::vector<double> PanelContributionModel::frequencies(int subcaseId,
                                                        const std::string& resultTypeName,
                                                        int gridId,
                                                        const std::string& component) const
{
    const auto* series = findSeries(subcaseId, resultTypeName, gridId, component);
    return series != nullptr ? series->frequencies : std::vector<double> {};
}

std::optional<PanelContributionModel::PointData> PanelContributionModel::pointData(
    int subcaseId, const std::string& resultTypeName, int gridId,
    const std::string& component, double frequency) const
{
    const auto* series = findSeries(subcaseId, resultTypeName, gridId, component);
    if (series == nullptr || series->frequencies.empty()) {
        return std::nullopt;
    }
    const double lower = series->frequencies.front();
    const double upper = series->frequencies.back();
    if (frequency < lower - kFreqEps || frequency > upper + kFreqEps) {
        return std::nullopt;
    }
    const double hit = nearestFrequency(series->frequencies, frequency);
    const auto idx = static_cast<std::size_t>(
        std::lower_bound(series->frequencies.begin(), series->frequencies.end(), hit) - series->frequencies.begin());
    const auto& block = file_->blocks[series->blockIndices[idx]];
    PointData out;
    out.frequency = hit;
    out.panelContributions = panelValuesOf(block);
    out.totalResponse = totalResponseOf(block, out.panelContributions);
    return out;
}

std::optional<PanelContributionModel::ResponseSeries> PanelContributionModel::responseSeries(
    int subcaseId, const std::string& resultTypeName, int gridId,
    const std::string& component, double frequencyMin, double frequencyMax) const
{
    const auto* series = findSeries(subcaseId, resultTypeName, gridId, component);
    if (series == nullptr || series->frequencies.empty()) {
        return std::nullopt;
    }
    ResponseSeries out;
    for (std::size_t i = 0; i < series->frequencies.size(); ++i) {
        const double f = series->frequencies[i];
        if (f < frequencyMin - kFreqEps || f > frequencyMax + kFreqEps) {
            continue;
        }
        const auto& block = file_->blocks[series->blockIndices[i]];
        out.frequencies.push_back(f);
        const auto panels = panelValuesOf(block);
        out.total.push_back(totalResponseOf(block, panels));
        for (const auto& [name, value] : panels) {
            out.modes[name].push_back(value);
        }
    }
    if (out.frequencies.empty()) {
        return std::nullopt;
    }
    return out;
}

std::complex<double> PanelContributionModel::totalResponseOf(const PchReader::PchResultBlock& block,
    const std::map<QString, std::complex<double>>& panels)
{
    //design D6 共享化：委托共享模板（QString 实例化）
    return PostWindow::totalResponseOf(block, panels);
}

std::vector<std::complex<double>> PanelContributionModel::partialSumSeries(
    const ResponseSeries& series, const std::map<QString, double>& ratiosPercent, bool exclude)
{
    //design D6 共享化：委托共享模板（QString 实例化）
    return PostWindow::partialSumSeries(series, ratiosPercent, exclude);
}

std::vector<std::complex<double>> PanelContributionModel::differenceSeries(
    const ResponseSeries& series, const std::vector<std::complex<double>>& partialSum)
{
    //design D6 共享化：委托共享模板（QString 实例化）
    return PostWindow::differenceSeries(series, partialSum);
}

const PanelContributionModel::ComponentSeries* PanelContributionModel::findSeries(
    int subcaseId, const std::string& resultTypeName, int gridId,
    const std::string& component) const
{
    const auto subIt = index_.find(subcaseId);
    if (subIt == index_.end()) {
        return nullptr;
    }
    const auto typeIt = subIt->second.find(resultTypeName);
    if (typeIt == subIt->second.end()) {
        return nullptr;
    }
    const auto pointIt = typeIt->second.find(gridId);
    if (pointIt == typeIt->second.end()) {
        return nullptr;
    }
    const auto compIt = pointIt->second.find(component);
    return compIt != pointIt->second.end() ? &compIt->second : nullptr;
}

} // namespace PostWindow