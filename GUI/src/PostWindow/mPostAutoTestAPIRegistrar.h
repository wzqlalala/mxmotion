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
	* 后处理自动化测试 API 注册器（mx-autotest 平台的 L1 数据抽取原语）
	*
	* 定位：只提供"驱动原语"（开结果文件/列变量/取数值/截图），不写业务用例——
	* 业务用例全部在外层 mx-autotest 的 JSON 步骤脚本里（-e script.json 经
	* mAPIScriptExecutor 执行，每步 apiKey=下述 API 名）。
	*
	* 注册时机：mAppInitializer::initScriptExecutor（脚本模式启动时），
	* 经 getAPISchedulingServer 注册；全部为只读/低副作用操作。
	*
	* API 清单（命名遵循 mAPIServerTypes.h 规范 API_类名_功能名）：
	*   API_Result_OpenFiles      files（多值）——打开结果文件并建后处理树
	*                             完成语义 postImportIdle（由 mAppInitializer 挂策略）
	*   API_Result_ListVariables  ——当前后处理数据库的帧号/变量名清单（脚本探查用）
	*   API_Result_QueryValues    variable[必需]，frame/component/layer/complex/nodes/maxDump[可选]
	*                             ——按四分支读取协议（native→vtk→mxdb新→mxdb旧，
	*                             与 mPostQueryPanel::readVarCompones 同口径）取
	*                             Compones 值，返回 JSON 摘要+指定节点值（金样本对比用）
	*   API_Scene_Shot            out[必需]，target=panel|window[可选]，settleMs[可选]
	*                             ——截当前 Info dock 主部件或整窗 PNG（脚本内截图步骤）
	*
	* 强度报告 E2E API（tdr-export-audit E 线脚本化 2026-11-20；注入式入口——
	* 全部复用 mStrengthReportDlg 既有真实链，零业务逻辑新增）：
	*   API_Strength_OpenAndLoad  container[必需]——showInstance 打开强度报告对话框
	*                             并装载指定规则模板容器(.rtdoc)（slot_revalidate 真实链）
	*                             完成语义 strengthLoadIdle（mAppInitializer 挂策略）
	*   API_Strength_Config       json[必需]——注入项目级配置 JSON（手动工况/工况文本/
	*                             工况表格矩阵/results 录入/图片路径/基础区补录/开关，
	*                             键面见 mStrengthReportDlg::applyAutomationConfig），
	*                             同步完成；须在 OpenAndLoad 完成后调用
*   API_Strength_Export       out[必需]——一键导出（slot_oneClickExport 全链：
*                             装配前置/批量截图/缺项预检/引擎子进程），
*                             完成语义 strengthExportIdle（成败终态均算完成步，
*                             失败=步骤失败并携带汇总文案）
*
* 视口上下文恢复 E2E（2026-11-26 计划单元6；单步进程内自走真实链并断言）：
*   API_ViewportContext_E2E   无参数。前置：脚本先经 API_Result_OpenFiles 打开结果
*                             文件（当前视口=后处理3D=A），且会话里有前处理3D视口 B。
*                             在同一真实 App 里执行计划 §3.2 的 C1–C9 检查：面板一律
*                             按键名发功能区对应总线信号（与点按钮同链）打开；视口切换
*                             一律调 activateViewportByUser 统一入口，fromViewPage
*                             取 false（点击）与 true（视图页双击）各测一遍。
*                             返回 {pass,total,failed,checks:[{name,pass,detail}]}；
*                             任一失败置 error，步骤失败、退出码 4。同步完成
*/
	class MPOSTWINDOW_EXPORT mPostAutoTestAPIRegistrar : public QObject
	{
		Q_OBJECT
	public:
		static mPostAutoTestAPIRegistrar* getInstance();

		/*
		* 幂等注册全部测试 API 到 API 调度服务器。
		* 返回 false 表示调度服务器不可用（极少发生，调用方据此给出脚本启动错误）。
		*/
		bool ensureRegistered();

		/*
		* postImportIdle 完成条件探针：最近一次 API_Result_OpenFiles 之后是否
		* 已收到 finishedReadPostFileSig（先接线再触发导入，见 onResultOpenFiles）。
		* 多文件场景首个信号即视为完成（v1 约定，典型单文件够用）。
		*/
		bool importSettled() const;

	private:
		explicit mPostAutoTestAPIRegistrar(QObject* parent = nullptr);

		QVariant onResultOpenFiles(const APIServer::APIParams& params, QString& error);
		QVariant onResultListVariables(const APIServer::APIParams& params, QString& error);
		QVariant onResultQueryValues(const APIServer::APIParams& params, QString& error);
		QVariant onSceneShot(const APIServer::APIParams& params, QString& error);
		//强度报告 E2E 三 API（见类注释；纯注入入口）
		QVariant onStrengthOpenAndLoad(const APIServer::APIParams& params, QString& error);
		QVariant onStrengthConfig(const APIServer::APIParams& params, QString& error);
		QVariant onStrengthExport(const APIServer::APIParams& params, QString& error);
		//视口上下文恢复 E2E（见类注释；单步进程内自走真实链）
		QVariant onViewportContextE2E(const APIServer::APIParams& params, QString& error);

		bool _registered = false;
		qint64 _importStartMs = 0;
		qint64 _importFinishMs = 0;
	};
}
