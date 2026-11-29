#pragma once
#pragma execution_character_set("utf-8")

//【撤消重做视角随步】GUI 侧视角桥接。
// 渲染层相机态（mxr::CameraState）与几何引擎中立视角快照
//（EventDispatcher::mGeoViewState）互转：
//   - 注册：视口模型创建时把"取当前视角"提供者注入引擎——几何操作发起
//     与撤消时刻引擎回调取值，随撤消条目保存（不修改渲染层）；
//   - 回放：undo/redo 结果携带 restoredView，经 applyRestoredView 回放到
//     当前视口（保留当前窗口参数；矩阵由渲染层 paint 链每帧重算）。
// 无活动视口/渲染窗口（headless、启动早期）时返回无效快照，引擎侧
// 等价于该步不保存视角，行为与旧版本一致。

#include "MPreData_global.h"
#include "mGeoServerTypes.h"

namespace GeoServer
{
	class mGeoEngineHandle;
}

namespace MechPreData
{
	namespace GeoHistoryViewBridge
	{
		// 取当前视口视角（无活动视口/渲染窗口时返回无效快照 valid=false）。
		MPREDATA_EXPORT EventDispatcher::mGeoViewState captureCurrentView();

		// 把历史步携带的视角回放到当前视口（无效快照直接跳过，保持当前视角）。
		MPREDATA_EXPORT void applyRestoredView(const EventDispatcher::mGeoViewState& view);

		// 给引擎注册视角提供者（幂等；视口模型创建时调用，引擎随模型就绪）。
		MPREDATA_EXPORT void registerProviderForEngine(GeoServer::mGeoEngineHandle* engine);
	}
}
