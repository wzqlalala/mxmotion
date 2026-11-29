#include "mPostModelColorMap.h"

namespace PostWindow
{
	// 8 色板与渲染层 PostModelRenderDataProxyV2::ensureSolidColor 的 kPalette 同表
	//（该表源头=BasicData mPostMeshPartData1.cpp Color 表——改色三处同步）
	static const PostPartColor kModelColorPalette[8] = {
		{ 1.00f, 0.00f, 0.00f }, { 0.00f, 0.00f, 1.00f },
		{ 0.65f, 0.59f, 0.00f }, { 0.84f, 0.19f, 0.46f },
		{ 0.57f, 0.43f, 0.85f }, { 0.91f, 0.67f, 0.65f },
		{ 0.50f, 0.24f, 0.12f }, { 0.05f, 0.94f, 0.04f },
	};

	QHash<int, PostPartColor> postModelColorMap(int mode, const QVector<int>& allPartIds,
	                                            const PostMaterialSectionBuckets& buckets)
	{
		QHash<int, PostPartColor> out;
		if (mode != 1 && mode != 2)
			return out;   // 按部件：空覆盖表=渲染层回落缺省色板

		const QHash<QString, QVector<int>>& nameParts =
			(mode == 1) ? buckets.materialParts : buckets.sectionParts;

		// 先全部件置灰（无材料/无属性部件的最终色），再按桶盖色
		const PostPartColor kGray{ 0.8f, 0.8f, 0.8f };
		for (int partId : allPartIds)
			out.insert(partId, kGray);

		QStringList names = nameParts.keys();
		std::sort(names.begin(), names.end());   // 字典序=树分支同款，保颜色分配确定性
		int colorIndex = 0;
		for (const QString& name : names)
		{
			if (name == QStringLiteral("default"))
				continue;   // mxdb 无材料占位名（用户拍板 2026-11-23：置灰不算材料）
			const PostPartColor color = kModelColorPalette[static_cast<std::size_t>(colorIndex++) % 8];
			for (int partId : nameParts.value(name))
				out.insert(partId, color);
		}
		return out;
	}
}
