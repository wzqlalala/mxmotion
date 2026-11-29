#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include <QObject>
#include <QVariant>

#include "mpostwindow_global.h"
#include "mAPIServerTypes.h"

namespace PostWindow
{
	/*
	* 后处理批量命令注册器（Python 批量功能：命令行/脚本 API_ 族入口）
	*
	* 定位：把"批量"后处理操作收成可脚本化的注册 API——批量输出模态各阶云图/动画、
	* 批量提取节点/单元曲线、批量输出多工况变量云图（含最值位置）、批量创建多工况
	* 同变量多窗口同步视图。与 mPostAutoTestAPIRegistrar（只读/低副作用的自动化
	* 测试原语）互补，本注册器以"驱动真实链"为原则：全部复用云图面板/曲线控制器/
	* 视口管理器既有真实链，不旁路渲染。
	*
	* 注册时机：mAppInitializer::initScriptExecutor（脚本模式启动时），经
	* getAPISchedulingServer 注册。长任务 handler 内部 processEvents 泵收口
	*（同步完成），Python 侧经 executeAPIJsonRet/callAPI 同步等结果。
	*
	* API 清单（命名遵循 mAPIServerTypes.h 规范 API_类名_功能名）：
	*   API_Cloud_ExportModal     outputDir[必需]，caseName/orders/variable/component/
	*                             videoFormat/fps/markMaxMin/images/videos 可选
	*                             ——模态工况逐阶云图 PNG + 正弦逐档截帧动画视频
	*   API_Cloud_ExportCases     outputDir/variables[必需]，cases/component/framePolicy/
	*                             markMaxMin/summaryPath 可选
	*                             ——多工况变量云图批量输出（含最大/最小值位置汇总 CSV）
	*   API_Curve_ExtractBatch    ids/variable[必需]，objectType/components/layout/
	*                             pageName/csvPath/present 可选
	*                             ——批量节点/单元时间历程曲线提取落图（可选 CSV 导出）
	*   API_View_CreateCaseMatrix cases/variable[必需]，component/framePolicy/pageName/
	*                             layout/syncCamera 可选
	*                             ——多工况同变量多窗口同步视图（新页+网格布局+相机联动）
	*/
	class MPOSTWINDOW_EXPORT mPostBatchAPIRegistrar : public QObject
	{
		Q_OBJECT
	public:
		static mPostBatchAPIRegistrar* getInstance();

		/*
		* 幂等注册全部批量 API 到 API 调度服务器。
		* 返回 false 表示调度服务器不可用（调用方据此给出脚本启动错误）。
		*/
		bool ensureRegistered();

	private:
		explicit mPostBatchAPIRegistrar(QObject* parent = nullptr);

		QVariant onCloudExportModal(const APIServer::APIParams& params, QString& error);
		QVariant onCloudExportCases(const APIServer::APIParams& params, QString& error);
		QVariant onCurveExtractBatch(const APIServer::APIParams& params, QString& error);
		QVariant onViewCreateCaseMatrix(const APIServer::APIParams& params, QString& error);

		bool _registered = false;
	};
}
