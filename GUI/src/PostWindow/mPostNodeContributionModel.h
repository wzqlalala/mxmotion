#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

// =============================================================================
// mPostNodeContributionModel —— 节点贡献量分析纯数据模型（NVH工具集第三壳数据层，
// openspec add-node-contribution-analysis design D3）
//
// 数据形态照抄节点贡献量结果文件（H3D）：文件 → 工况（名字可重复，序号文件内
// 唯一）→ 响应点（逐频点复响应：幅值 + 相位弧度，频率表挂工况）/ 结果集（各
// 响应点的峰值频率表）。查询面只认三把键：工况序号、响应点 ID、结果集名。
//
// 读取入口留空位（需求袋 Q20：读取器由他人开发，2026-11-25 用户裁定我方先做
// 界面）：loadFromFile 只转调自由函数 readNodeContributionFile，占位实现恒失败
// 并给出「读取入口尚未接入」；读取器到位后只需替换该自由函数的实现，模型与
// 外壳零改动。读取失败时模型状态不变（外壳界面不变，design D4）。
//
// 纯 STL 数据 + QString 键工具，无 GUI、无 pch 依赖；供 mPostNodeContributionPanel
// 与单测消费。读文件路径窄字节须 toLocal8Bit（中文 Windows 坑，家族契约）。
// =============================================================================

#include "mpostwindow_global.h"

#include <QString>

#include <complex>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace PostWindow {

//单响应点（一个工况下）：逐频点复响应拆成幅值 + 相位（弧度）两列，与所属工况
//的频率表等长、逐位对应
struct NodeResponsePoint
{
	int id = -1;
	std::vector<double> magnitude;   //幅值
	std::vector<double> phase;       //相位（弧度）
};

//结果集：某工况下各响应点的峰值频率表（响应点 ID → 升序频率，Hz）
struct NodeResultSet
{
	std::string name;
	std::map<int, std::vector<double>> peakFrequencies;
};

//工况：序号（文件内唯一，名字可重复时靠序号区分）+ 频率表（Hz 升序）+ 响应点
//全集 + 结果集全集
struct NodeSubcase
{
	int index = -1;
	std::string name;
	std::vector<double> frequencies;          //Hz 升序
	std::vector<NodeResponsePoint> points;
	std::vector<NodeResultSet> resultSets;
};

//一个节点贡献量结果文件的聚合数据
struct NodeContributionData
{
	std::vector<NodeSubcase> subcases;
};

//读取入口（占位，Q20）：读取器由他人开发。契约——成功返回 true 并填充 data；
//失败返回 false 且 *errorMessage 给出原因；path 为本地 8 位编码窄字节。
MPOSTWINDOW_EXPORT bool readNodeContributionFile(const std::string& filePath,
	NodeContributionData* data, std::string* errorMessage);

//PostWindow DLL 导出：单测与外壳消费本模型（照 PanelContributionModel 模式）
class MPOSTWINDOW_EXPORT NodeContributionModel
{
public:
	NodeContributionModel() = default;

	//读文件并聚合（只转调 readNodeContributionFile 后 adopt）；失败返回 false 且
	//模型保持读取前状态（外壳界面不变）。filePath 为本地 8 位编码窄字节
	bool loadFromFile(const std::string& filePath, std::string* errorMessage = nullptr);

	//直接接管一份数据（读取器单测 / 外壳单测注入；兼作 loadFromFile 成功路径）
	void adopt(NodeContributionData&& data, const std::string& sourcePath = std::string());

	//清空到未加载态
	void reset();

	bool isLoaded() const { return loaded_; }

	//已加载文件路径（窄字节，本地 8 位编码；未加载为空）
	const std::string& sourcePath() const { return sourcePath_; }

	//工况全集（文件序；未加载为空）
	const std::vector<NodeSubcase>& subcases() const { return data_.subcases; }

	//按序号取工况（未命中返回 nullptr）
	const NodeSubcase* subcase(int index) const;

	//—— 文件级选项集（加载结果页三个下拉的回填源，design D4）——

	//响应点 ID 并集，升序
	std::vector<int> responsePointIds() const;

	//结果集名（去重，首次出现序；名字含 "Fluid" 的排在前——design D3）
	std::vector<std::string> resultSetNames() const;

	//—— 数据查询（三把键：工况序号 / 响应点 ID / 结果集名）——

	//工况频率表（Hz 升序；工况未命中返回空）
	std::vector<double> frequencies(int subcaseIndex) const;

	//响应点复响应序列（与频率表逐位对应；工况或响应点未命中返回 nullopt）
	std::optional<std::vector<std::complex<double>>> responseSeries(int subcaseIndex,
		int pointId) const;

	//峰值频率表（升序；任一键未命中返回空）
	std::vector<double> peakFrequencies(int subcaseIndex, int pointId,
		const std::string& resultSetName) const;

	//工况名里的方向字母：从名字末尾往前找第一个 X / Y / Z（其后不再跟英文字母，
	//如 "NTF_011_X" → "X"、"NTF_011_XY" → "Y"）；没有则返回空串
	static std::string directionLetter(const std::string& subcaseName);
	//按工况序号取方向字母（工况未命中或名字里没有均为空串）
	std::string directionLetter(int subcaseIndex) const;

private:
	NodeContributionData data_;
	std::string sourcePath_;
	bool loaded_ = false;
};

} // namespace PostWindow
