#pragma once
#pragma execution_character_set("utf-8")

//QT
#include <QObject>
#include <QString>
#include <QStringList>
#include <QByteArray>
#include <QList>
#include <QHash>
#include <functional>

//Common
#include "mPostSessionProvider.h"

/*
* 后处理会话协调器（PostWindow 侧，单例）
*
* 实现 MechCommon::IPostSessionParticipant，供 MainWindow 侧会话编排
* （mMxsesRestore）经提供者间接调用，完成 .mxses 会话的后处理接入：
*   - 采集：后处理模型的结果文件路径（结果跳转注册表原始清单，importedResultFilesOfModel）
*     + 后处理树云图条目（mPostTreeView::collectCloudItems）序列化块；
*   - 恢复：模型/视口由编排方同步重建后，按队列串行异步重导入结果文件
*     （mPostInfoHub::import3DResult 漏斗，落库到当前模型），每个导入完成
*     （updateResultTreeSig 唯一发射点）后回放该模型的云图条目并启动下一个；
*     全部完成后触发一次性回调（编排方延迟收尾：布局重放/激活/解除置灰）。
*
* 时序约定：本单例在 mPostBrowserWindow 构造最先处实例化并自注册，保证对
* updateResultTreeSig 的连接先于 mPostBrowserWindow 的同名连接——导入完成时
* 回放先运行（云图根填非空，使后续 updateResultTree 跳过初始视口创建分支，
* 多视口模型不产生游离协议名视口）。
*/
namespace PostWindow
{
	class mPostSessionCoordinator : public QObject, public MechCommon::IPostSessionParticipant
	{
		Q_OBJECT
	public:
		static mPostSessionCoordinator* getInstance();

		//--- IPostSessionParticipant ---
		void collectPostSessionEntry(int modelID,
			QStringList& resultFiles, QByteArray& postItemsChunk) override;
		void attachPostTree(int modelID) override;
		void syncPostPanelToViewport(int modelID, int viewportID) override;
		void queuePostResultImport(int modelID, const QStringList& resultFiles,
			const QByteArray& postItemsChunk, const QHash<QString, QByteArray>& guiChunks) override;
		void kickPostRestoreQueue() override;
		void setPostRestoreDoneCallback(std::function<void()> onDone) override;
		int pendingPostRestoreCount() const override;

	private:
		explicit mPostSessionCoordinator(QObject* parent = nullptr);

		struct PendingEntry
		{
			int modelID = -1;
			QStringList resultFiles;
			QByteArray postItemsChunk;
			QHash<QString, QByteArray> guiChunks;   //视口名→GUI状态白名单快照（可空）
		};

		//启动队首导入（空闲时）；队列空则触发完成回调
		void startHeadImport();
		//导入完成（updateResultTreeSig 且恢复中）：回放队首条目并驱动队列
		void onImportFinished();
		//导入失败（postResultImportFailedSig 且恢复中）：回滚该条新建的空模型后
		//跳过队首条目并驱动队列（读线程失败/结果库无效时无 updateResultTreeSig，
		//缺此会永久卡在 _importing）。postModelID 为失败链捕获的宿主模型ID，
		//恢复条目模型由编排方新建（无注册表登记），回滚按队列条目的 modelID 自理
		void onImportFailed(int postModelID);

		/*
		* 把该模型各视口的GUI状态快照落回 guidata 并按保存态重驱动（须在
		* applyResultToViewports 的默认级联返回之后调用——默认级联强制首工况
		* 首帧，先落的快照会被它覆盖）。逐视口串行，只用云图面板既有公开入口：
		*   selectCaseByName → 按保存工况重建帧表/变量表（回填的数据源；其收尾
		*     只记脏不绘制，面板停在"待生效"态）；
		*   deserializeSessionState → 快照原地落 guidata（对象归视口私有数据所有）；
		*   discardPendingCloudSelection → 丢弃级联留下的待生效选择（否则回填时
		*     面板优先，分量/层/复数被各列表默认项顶掉）；
		*   reloadCloudFromGUIData → 面板全控件按 guidata 回填并整幅重绘
		*   （已应用=恢复云图；未应用=按保存帧绑定几何+模型颜色；向量图/截面剖切
		*   在绘制链尾自动重放）。
		* 保存的工况/帧在当前结果中查无（结果文件变更、派生工况未物化）时保持
		* 默认级联的显示，其余状态（图例/磨平/缓存快照等）照常恢复
		*/
		void restoreViewportGuiState(int modelID, const QHash<QString, QByteArray>& guiChunks);

		static mPostSessionCoordinator* _instance;
		QList<PendingEntry> _queue;
		bool _importing = false;
		std::function<void()> _onAllDone;
	};
}
