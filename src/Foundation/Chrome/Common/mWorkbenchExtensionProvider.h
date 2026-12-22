#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include <functional>
#include <set>
#include <vector>

#include <QByteArray>
#include <QDataStream>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>

#include "mCommon_global.h"
#include "mModelStruct.h"

class QMainWindow;
class QMenu;
class QTreeView;

namespace MechMainWindow
{
	class IRibbonHost;
}

namespace MechPreData
{
	class mTreeModel;
	struct mTreeItem;
}

namespace ModelData
{
	class mModelData;
}

/*
* 工作台通用扩展宿主接口（Base 平台层零业务耦合扩展点）
*
* 设计目标：
* 1. RebuildGUI 底座仅提供通用宿主扩展协议（Ribbon 菜单栏、前处理模型树、参数面板复位、
*    .mxcae/.mxses/模型复制二进制流扩展段、启动期动态扩展加载），不依赖任何特定学科或
*    垂类业务模块的头文件与类型；
* 2. 各业务扩展模块在独立动态库（命名约定：MxExt_<Name>，导出 C 入口
*    `mxRegisterWorkbenchExtension`）中实现下列接口并在启动期完成自注册。
*/
namespace MechCommon
{
	/*
	* 1. 工作台生命周期与菜单装配接口（由组合根 mAppInitializer 统一驱动）
	*/
	class COMMON_EXPORT IWorkbenchModule
	{
	public:
		virtual ~IWorkbenchModule() = default;

		// 扩展模块唯一标识
		virtual QString moduleId() const = 0;

		// 可选扩展启动页图片路径（如 ":/mMainWidgets/Icon/..."；返回空串时沿用底座默认启动图）
		virtual QString splashImagePath() const
		{
			return QString();
		}

		// 主窗口与默认菜单栏创建完成后调用（早于 ThemeManager::applyAll，注册的控件自动应用主题/尺寸档位）
		virtual void onMainWindowCreated(QMainWindow* mainWindow,
			MechMainWindow::IRibbonHost* ribbonHost) = 0;

		// 首帧绘制与 Python 初始化完成后调用（用于注册扩展 Python API 或处理命令行启动参数）
		virtual void onStartupFinished(const QStringList& startupFiles, bool pythonInitialized)
		{
			Q_UNUSED(startupFiles);
			Q_UNUSED(pythonInitialized);
		}
	};

	COMMON_EXPORT void registerWorkbenchModule(IWorkbenchModule* module);
	COMMON_EXPORT const QList<IWorkbenchModule*>& workbenchModules();

	// 扫描运行目录及 extensions 子目录下的 MxExt_* 动态库并调用其注册入口（幂等）
	COMMON_EXPORT void loadWorkbenchExtensions();
	COMMON_EXPORT void setPluginSdkHostPointer(void* sdkHostPtr);
	COMMON_EXPORT void* pluginSdkHostPointer();

	/*
	* 2. 前处理模型树扩展贡献者接口（由 mTreeModel 与 mTreeView 统一驱动）
	*    扩展模块自定义节点类型建议使用 >= 20000 的本地整数段存入 mItemKey::_treeType，
	*    避免修改公共基础库 MxFunctions::BrowserTreeType 枚举。
	*/
	class COMMON_EXPORT IPreTreeContributor
	{
	public:
		virtual ~IPreTreeContributor() = default;

		// 判断节点类型是否归属本扩展模块（用于重命名、选中、右键等事件分发）
		virtual bool isCustomTreeType(int treeType) const
		{
			Q_UNUSED(treeType);
			return false;
		}

		// 模型根下默认分组列表构建完成后调用：可按需插入或追加扩展一级分组节点
		virtual void customizeModelGroupItems(int modelID, QVector<MechPreData::mTreeItem*>& groups)
		{
			Q_UNUSED(modelID);
			Q_UNUSED(groups);
		}

		// 全量刷新模型树（打开 .mxcae / 恢复 .mxses / 复制模型 / updateModelTree 信号）时填充扩展子树
		virtual void populateModelTree(QTreeView* treeView, MechPreData::mTreeModel* treeModel,
			ModelData::mModelData* modelData, int modelID)
		{
			Q_UNUSED(treeView);
			Q_UNUSED(treeModel);
			Q_UNUSED(modelData);
			Q_UNUSED(modelID);
		}

		// 自定义节点重命名校验与同步；返回 true 表示校验通过并以 inOutNewName 更新节点显示名
		virtual bool handleRename(MechPreData::mTreeModel* treeModel, MechPreData::mTreeItem* item,
			int modelID, int treeType, int phyID, const QString& oldName, QString& inOutNewName)
		{
			Q_UNUSED(treeModel);
			Q_UNUSED(item);
			Q_UNUSED(modelID);
			Q_UNUSED(treeType);
			Q_UNUSED(phyID);
			Q_UNUSED(oldName);
			Q_UNUSED(inOutNewName);
			return false;
		}

		// 单选点击自定义节点：切换参数面板、更新视口高亮，并可通过 outRibbonTabName 指定关联菜单页签
		virtual bool handleSingleClick(QTreeView* treeView, MechPreData::mTreeModel* treeModel,
			int modelID, int treeType, int phyID, QString& outRibbonTabName)
		{
			Q_UNUSED(treeView);
			Q_UNUSED(treeModel);
			Q_UNUSED(modelID);
			Q_UNUSED(treeType);
			Q_UNUSED(phyID);
			Q_UNUSED(outRibbonTabName);
			return false;
		}

		// 同类型多选点击自定义节点
		virtual bool handleMultiSelectClick(QTreeView* treeView, MechPreData::mTreeModel* treeModel,
			int modelID, int treeType, const std::vector<int>& phyIDs)
		{
			Q_UNUSED(treeView);
			Q_UNUSED(treeModel);
			Q_UNUSED(modelID);
			Q_UNUSED(treeType);
			Q_UNUSED(phyIDs);
			return false;
		}

		// 双击自定义节点；返回 true 表示事件已由扩展模块处理
		virtual bool handleDoubleClick(QTreeView* treeView, MechPreData::mTreeModel* treeModel,
			int modelID, int treeType, int phyID)
		{
			Q_UNUSED(treeView);
			Q_UNUSED(treeModel);
			Q_UNUSED(modelID);
			Q_UNUSED(treeType);
			Q_UNUSED(phyID);
			return false;
		}

		// 构建自定义节点右键菜单；返回 true 表示已向 menu 填充菜单项，由宿主统一弹出
		virtual bool buildContextMenu(QTreeView* treeView, MechPreData::mTreeModel* treeModel,
			QMenu* menu, int modelID, int treeType, const std::vector<int>& phyIDs)
		{
			Q_UNUSED(treeView);
			Q_UNUSED(treeModel);
			Q_UNUSED(menu);
			Q_UNUSED(modelID);
			Q_UNUSED(treeType);
			Q_UNUSED(phyIDs);
			return false;
		}

		// 在宿主内置节点（ModelRootItem / ModelParentItem / ModelChildItem）右键菜单末尾追加扩展动作
		virtual void extendBuiltInContextMenu(QTreeView* treeView, MechPreData::mTreeModel* treeModel,
			QMenu* menu, int modelID, int treeType, const std::vector<int>& phyIDs)
		{
			Q_UNUSED(treeView);
			Q_UNUSED(treeModel);
			Q_UNUSED(menu);
			Q_UNUSED(modelID);
			Q_UNUSED(treeType);
			Q_UNUSED(phyIDs);
		}

		// 收集选中节点需显示的 3D 符号标签（mSymbolController）
		virtual void collectVisibleSymbols(int modelID, int treeType, int phyID,
			std::vector<QString>& outShowSymbols)
		{
			Q_UNUSED(modelID);
			Q_UNUSED(treeType);
			Q_UNUSED(phyID);
			Q_UNUSED(outShowSymbols);
		}

		// 树选中集合变更完成通知（供扩展模块同步自定义视口图形状态）
		virtual void onTreeSelectionUpdated(int modelID, const QList<mItemKey>& selectedKeys)
		{
			Q_UNUSED(modelID);
			Q_UNUSED(selectedKeys);
		}

		// 几何/网格部件删除联动清理通知
		virtual void onPartsDeleted(int modelID, const std::set<int>& deletedPartIDs)
		{
			Q_UNUSED(modelID);
			Q_UNUSED(deletedPartIDs);
		}

		// 模型清空重建（旧 modelID 替换为 newModelID）通知
		virtual void onModelCleared(int oldModelID, int newModelID)
		{
			Q_UNUSED(oldModelID);
			Q_UNUSED(newModelID);
		}

		// 模型删除清理通知
		virtual void onModelRemoved(int modelID)
		{
			Q_UNUSED(modelID);
		}
	};

	COMMON_EXPORT void registerPreTreeContributor(IPreTreeContributor* contributor);
	COMMON_EXPORT const QList<IPreTreeContributor*>& preTreeContributors();

	/*
	* 3. 模型数据流扩展块参与者接口（.mxcae 工程读写 / .mxses 会话读写 / 复制模型 共用）
	*    当全部参与者均无扩展数据时写入 0 字节，与未挂扩展的纯底座文件保持 100% 字节级兼容。
	*/
	class COMMON_EXPORT IModelStreamParticipant
	{
	public:
		virtual ~IModelStreamParticipant() = default;

		// 参与者唯一标识（写入扩展数据块头部，用于按标识分发反序列化）
		virtual QString participantId() const = 0;

		// 序列化指定模型的扩展数据；无扩展数据时返回空 QByteArray
		virtual QByteArray serializeModel(int modelID) const = 0;

		// 反序列化扩展数据至指定模型
		virtual void deserializeModel(int modelID, const QByteArray& payload) = 0;

		// 清空指定模型的扩展数据（反序列化前由宿主自动调用）
		virtual void clearModel(int modelID) = 0;
	};

	COMMON_EXPORT void registerModelStreamParticipant(IModelStreamParticipant* participant);
	COMMON_EXPORT const QList<IModelStreamParticipant*>& modelStreamParticipants();

	// 紧随 `stream << *modelData` / `stream >> *modelData` 调用的模型扩展尾块读写辅助接口
	COMMON_EXPORT void writeModelExtensionStream(QDataStream& out, int modelID);
	COMMON_EXPORT void readModelExtensionStream(QDataStream& in, int modelID);

	/*
	* 4. 参数面板总复位回调（mInfoWindow::unEditInfoWindow 触发）
	*/
	using PanelUneditCallback = std::function<void(bool clearPicked)>;
	COMMON_EXPORT void registerPanelUneditCallback(PanelUneditCallback callback);
	COMMON_EXPORT void notifyPanelUneditCallbacks(bool clearPicked);
}
