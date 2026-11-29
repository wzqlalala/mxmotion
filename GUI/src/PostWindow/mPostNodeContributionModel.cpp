//-----------------------------------------------------------------------------
// mPostNodeContributionModel —— 节点贡献量分析纯数据模型实现（design D3）
//
// 纯查询聚合，无 GUI 依赖。读取入口 readNodeContributionFile 为占位实现（需求袋
// Q20：读取器由他人开发）——到位后只替换该函数，查询面与外壳零改动。
//-----------------------------------------------------------------------------

#include "mPostNodeContributionModel.h"

#include <algorithm>
#include <cctype>

namespace PostWindow {

//读取入口占位（Q20）：读取器到位后替换本函数实现（契约见头文件）
bool readNodeContributionFile(const std::string& filePath, NodeContributionData* data,
	std::string* errorMessage)
{
	(void)filePath;
	(void)data;
	if (errorMessage != nullptr) {
		*errorMessage = "读取入口尚未接入";
	}
	return false;
}

bool NodeContributionModel::loadFromFile(const std::string& filePath,
	std::string* errorMessage)
{
	NodeContributionData data;
	std::string error;
	if (!readNodeContributionFile(filePath, &data, &error)) {
		if (errorMessage != nullptr) {
			*errorMessage = error.empty() ? std::string("读取节点贡献量结果文件失败") : error;
		}
		return false;   //失败不改模型状态（外壳界面不变，design D4）
	}
	adopt(std::move(data), filePath);
	return true;
}

void NodeContributionModel::adopt(NodeContributionData&& data, const std::string& sourcePath)
{
	data_ = std::move(data);
	sourcePath_ = sourcePath;
	loaded_ = true;
}

void NodeContributionModel::reset()
{
	data_ = NodeContributionData();
	sourcePath_.clear();
	loaded_ = false;
}

const NodeSubcase* NodeContributionModel::subcase(int index) const
{
	for (const auto& sc : data_.subcases) {
		if (sc.index == index) {
			return &sc;
		}
	}
	return nullptr;
}

namespace {

//大小写不敏感的子串包含（结果集名 "Fluid" 判定用）
bool containsNoCase(const std::string& text, const std::string& needle)
{
	const auto lower = [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	};
	return std::search(text.begin(), text.end(), needle.begin(), needle.end(),
		[&lower](char a, char b) { return lower(a) == lower(b); }) != text.end();
}

} // namespace

std::vector<int> NodeContributionModel::responsePointIds() const
{
	std::vector<int> ids;
	for (const auto& sc : data_.subcases) {
		for (const auto& point : sc.points) {
			ids.push_back(point.id);
		}
	}
	std::sort(ids.begin(), ids.end());
	ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
	return ids;
}

std::vector<std::string> NodeContributionModel::resultSetNames() const
{
	//首次出现序去重，再把含 "Fluid" 的名字整体提前（稳定划分，组内保持出现序）
	std::vector<std::string> names;
	for (const auto& sc : data_.subcases) {
		for (const auto& rs : sc.resultSets) {
			if (std::find(names.begin(), names.end(), rs.name) == names.end()) {
				names.push_back(rs.name);
			}
		}
	}
	std::stable_sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
		const bool aFluid = containsNoCase(a, "Fluid");
		const bool bFluid = containsNoCase(b, "Fluid");
		return aFluid && !bFluid;
	});
	return names;
}

std::vector<double> NodeContributionModel::frequencies(int subcaseIndex) const
{
	const NodeSubcase* sc = subcase(subcaseIndex);
	return sc != nullptr ? sc->frequencies : std::vector<double>();
}

std::optional<std::vector<std::complex<double>>> NodeContributionModel::responseSeries(
	int subcaseIndex, int pointId) const
{
	const NodeSubcase* sc = subcase(subcaseIndex);
	if (sc == nullptr) {
		return std::nullopt;
	}
	for (const auto& point : sc->points) {
		if (point.id != pointId) {
			continue;
		}
		//幅值/相位两列须与频率表等长（数据契约；不等长视为该点无有效响应）
		if (point.magnitude.size() != sc->frequencies.size()
			|| point.phase.size() != sc->frequencies.size()) {
			return std::nullopt;
		}
		std::vector<std::complex<double>> series;
		series.reserve(sc->frequencies.size());
		for (std::size_t i = 0; i < sc->frequencies.size(); ++i) {
			series.push_back(std::polar(point.magnitude[i], point.phase[i]));
		}
		return series;
	}
	return std::nullopt;   //该工况下没有这个响应点
}

std::vector<double> NodeContributionModel::peakFrequencies(int subcaseIndex, int pointId,
	const std::string& resultSetName) const
{
	const NodeSubcase* sc = subcase(subcaseIndex);
	if (sc == nullptr) {
		return std::vector<double>();
	}
	for (const auto& rs : sc->resultSets) {
		if (rs.name != resultSetName) {
			continue;
		}
		const auto it = rs.peakFrequencies.find(pointId);
		if (it == rs.peakFrequencies.end()) {
			break;
		}
		std::vector<double> peaks = it->second;
		std::sort(peaks.begin(), peaks.end());
		return peaks;
	}
	return std::vector<double>();
}

std::string NodeContributionModel::directionLetter(const std::string& subcaseName)
{
	for (std::size_t i = subcaseName.size(); i-- > 0;) {
		const char c = subcaseName[i];
		const bool axis = (c == 'X' || c == 'Y' || c == 'Z');
		const bool nextIsLetter = (i + 1 < subcaseName.size())
			&& std::isalpha(static_cast<unsigned char>(subcaseName[i + 1])) != 0;
		if (axis && !nextIsLetter) {
			return std::string(1, c);
		}
	}
	return std::string();
}

std::string NodeContributionModel::directionLetter(int subcaseIndex) const
{
	const NodeSubcase* sc = subcase(subcaseIndex);
	return sc != nullptr ? directionLetter(sc->name) : std::string();
}

} // namespace PostWindow
