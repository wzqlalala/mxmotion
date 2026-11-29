#pragma once
// ---------------------------------------------------------------------------
// mPostModelColorMap.h —— 模型颜色渲染的数据映射面（2026-11-23 工具栏接入）
//
// 角色：后处理"模型颜色"（按部件/按材料/按属性）分桶取色的纯数据函数集中地。
// 消费方：mPostDisplayMenuFunction（工具栏信号→渲染应用）、tests/PostWindow
// 单测（无头直调）。不触视口/渲染/读取器。
//
// 模式值域（与 mPostGUIData::_modelColorMode 同号）：
//   0=按部件（渲染层回落缺省 8 色板，映射表为空）、1=按材料、2=按属性（截面）。
//
// 颜色载体用 POD（PostPartColor）而非 QVector3D：无头测试 exe 引入 QtGui
// 符号会拉起 Qt5Guid.dll 加载（本仓测试进程 PATH 搜索异常失效黑历史，
// tests/PostWindow/CMakeLists 头注），POD 零额外依赖。
// -------------------------------------------------------------------
#include <QHash>
#include <QString>
#include <QVector>

#include "mpostwindow_global.h"   // MPOSTWINDOW_EXPORT（测试 exe 经导出符号链接本纯函数）

namespace PostWindow
{
	// 部件颜色（0-1 线性 RGB；渲染侧转 glm::vec3）
	struct PostPartColor
	{
		float r = 0.8f;
		float g = 0.8f;
		float b = 0.8f;
	};

	// 材料/截面名 → 部件号表（归桶口径见 mPostTreeSetOps.cpp postMaterialSectionBuckets：
	// 桥模型旁路，v06+ 语料有值、v01-v05 恒空=旧链同口径；材料名 "default" 占位也入桶，
	// 截面名滤 "default"）
	struct PostMaterialSectionBuckets
	{
		QHash<QString, QVector<int>> materialParts;
		QHash<QString, QVector<int>> sectionParts;
	};

	// 归桶实现住 mPostTreeSetOps.cpp（数据源=桥会话真身，与树材料/属性分支同一份）。
	// postName=结果登记名（空=按 findPostCorpusQuery 的名字解析口径取当前模型的
	// 结果，树重建同口径）；多后处理模型并存时按视口登记名取对应该模型的桶
	// （X1 1c 名键教训：空名对已登记视口恒不命中）
	MPOSTWINDOW_EXPORT PostMaterialSectionBuckets postMaterialSectionBuckets(const QString& postName = QString());

	// 模型颜色渲染：分桶→部件颜色映射（纯函数，无 GUI 依赖，单测覆盖）。
	// mode：0=按部件→返回空表（调用方下发空覆盖表=渲染层回落缺省色板，与旧
	// SolidColor 伪变量行为等价）；1=按材料；2=按属性。
	// 按材料/按属性：桶名字典序排序（与树分支同款）后按序取 8 色板（与渲染层
	// ensureSolidColor kPalette 同表，改色须两侧同步）循环赋色；桶名 "default"
	//（mxdb 无材料占位名）不入色；不在任何非 default 桶的部件置灰 (0.8,0.8,0.8)。
	// allPartIds=当前后处理模型全部件号表（置灰判定全集；比桶并集多的部件即无归属）
	MPOSTWINDOW_EXPORT QHash<int, PostPartColor> postModelColorMap(int mode, const QVector<int>& allPartIds,
	                                                            const PostMaterialSectionBuckets& buckets);
}
