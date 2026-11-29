#include "mIMxdbFileNewChain.h"

#include "PostBridge/MxPostTranslate.h"

// V2 桥会话语料（P4-b T0：postbridge::PostCorpus——原渲染侧私有桥会话类型
// 已迁 PostSourceBridge 仓并更名；头经 BasicData 安装树 PostBridge/PostCorpus.h
// 可见，PostIOFile 经 PostBridgeProjector→PostBridge 传递获得该包含路径——
// 仅本 cpp 消费，公共头保持零渲染私有依赖）
#include "PostBridge/PostCorpus.h"

// P4-b T1：q 薄壳（PostCorpusQuery）——发放面 findPostCorpusQuery 的构造源；
// 同上包含路径（PostBridgeStatic/PostBridgeProjectorStatic 传递），公共头仅前向
// 声明不引
#include "PostBridge/PostCorpusQuery.h"

// P4-b 活跃组 T3c：集合五族会话存储（PostSetStore，PSB 9e9d323）——发放面
// findPostSetStore 的类型；同上包含路径
#include "PostBridge/PostSetStore.h"

// 播种对账探针（P4-b 面板迁移工具，收口批统一拆）：头在 PostWindow 库，PostIOFile
// 目标未挂该 include 路径，按 cpp 相对路径引入（PanelShadowProbe 是单头组件）

#include "mGlobalSignals.h"
// 空名查询的缺省解析（currentModelPostName）：只读当前模型及其视口绑定的结果名
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/REBUILD_PostRend.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QThread>

#include <algorithm>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>
#include <vector>

namespace MIOFile
{
	// 导入层帧名推导已随投影层退役删除（帧名只在旧 db _frameName 消费；帧表
	// 登记处经 PSB FrameMetadata 提供工况/时间，无帧名概念）。

	// ---- MxNewChainSession：new 模式（X1 1d-C 起 session-only：只翻译积累
	// V2 会话数据面，不再投影任何 db 产物） ----

	// 整部件都是未知类型单元（桥的 unsupported 清单）且没有任何可显示内容的部件：
	// 网格块无单元、无离散对象、无 CY_ 占位。模型里没有它的网格，给输出窗口红色
	// 错误行（outputMessageSig 的类型 2 只着色不弹框）；部分单元被跳过的部件不报。
	static void reportDroppedMxdbParts(const postbridge::MxPostModel& model)
	{
		if (model.unsupported.empty() || !model.engineering)
			return;
		const auto& parts = model.engineering->parts;
		std::map<std::string, std::vector<std::size_t>> indexOfName;
		for (std::size_t i = 0; i < parts.size(); ++i)
			indexOfName[parts[i].name].push_back(i);
		std::vector<bool> hasContent(parts.size(), false);
		for (const auto& block : model.engineering->blocks)
		{
			if (block.cell_ids.empty())
				continue;
			for (std::size_t i = 0; i < parts.size(); ++i)
				if (parts[i].id == block.part)
					hasContent[i] = true;
		}
		for (const auto& owner : model.discretePartOwners)
			if (owner.second < parts.size())
				hasContent[owner.second] = true;
		for (std::size_t owner : model.placeholderPartOwners)
			if (owner < parts.size())
				hasContent[owner] = true;
		std::map<std::size_t, std::set<std::string>> dropped;
		for (std::size_t k = 0; k < model.unsupported.size(); ++k)
		{
			const auto found = indexOfName.find(model.unsupported[k].first);
			if (found == indexOfName.end())
				continue;
			for (std::size_t i : found->second)
				if (!hasContent[i])
					dropped[i].insert(k < model.unsupportedTypeNames.size()
										  ? model.unsupportedTypeNames[k]
										  : std::string());
		}
		if (dropped.empty())
			return;
		QStringList items;
		for (const auto& entry : dropped)
		{
			QStringList types;
			for (const auto& type : entry.second)
				types << QString::fromStdString(type);
			items << QStringLiteral("%1（%2）").arg(QString::fromStdString(parts[entry.first].name),
													types.join(QStringLiteral("、")));
		}
		MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
			2, QStringLiteral("以下部件未显示：其全部单元为暂不支持的类型——%1。其余内容已导入。")
				   .arg(items.join(QStringLiteral("、"))),
			true);
	}

	struct MxNewChainSession::Impl
	{
		// 初始帧桥模型（shared 持有：克隆源/网格基 + T8 V2 会话数据源——重译件/
		// 别名统一以 shared_ptr 保活，供 makeBridgeSessionOpaque 装配 V2 会话）
		std::shared_ptr<postbridge::MxPostModel> model0;
		std::uint64_t model0Hash = 0;   // 内容哈希：逐帧内嵌模型全同时复用初始翻译

		// T8（P4-a）：V2 数据面积累（projectResult 成功帧登记——与 live db 在场
		// 帧 1:1，"与旧链 1:1 对账基线"同口径；失败/跳帧不登记=db 同席缺席）
		struct BridgeFrameRecord
		{
			int frameId = 0;
			std::shared_ptr<const postbridge::MxPostModel> model; // 治理模型（同内容帧=初始模型别名）
			postbridge::FrameMetadata metadata;
			QString file;
		};
		std::vector<BridgeFrameRecord> bridgeFrames;
		// V2 语料会话缓存（真身=postbridge::PostCorpus，P4-b T0 起；登记面
		// shared_ptr<void> 不透明过手不变）——makeBridgeSessionOpaque 惰性一次；
		// 重导失效
		std::shared_ptr<void> bridgeSession;
		// 产品线（导入侧经 setProductLine 交来，缺省隐式=既有行为）。构造
		// PostCorpus 时透传给值层，值层按需重开帧文件取值时按它选读器
		MxdbReader::MxdbProductLine productLine = MxdbReader::MxdbProductLine::Implicit;
	};

	MxNewChainSession::MxNewChainSession() : _impl(new Impl) {}
	MxNewChainSession::~MxNewChainSession() = default;

	void MxNewChainSession::setProductLine(MxdbReader::MxdbProductLine line)
	{
		_impl->productLine = line;
		// 桥会话若已装配，它内部固化的是旧产品线的读器选择，必须作废重建；
		// 正常导入流程在首次 makeBridgeSessionOpaque 之前设置，此处为防误用兜底
		_impl->bridgeSession.reset();
	}

	bool MxNewChainSession::projectInitial(const MxdbReader::MxdbInitialFrame& frame)
	{
		try
		{
			_impl->model0 = std::make_shared<postbridge::MxPostModel>(
				postbridge::translateModel(
					frame, MxPostStruct::MeshRef{ MxPostStruct::MeshId(1), 1 }));
			_impl->model0Hash = postbridge::hashInitialFrameContent(frame);
			reportDroppedMxdbParts(*_impl->model0);
			// T8：重导（同会话对象复用）时旧 V2 登记/会话缓存整体失效
			_impl->bridgeFrames.clear();
			_impl->bridgeSession.reset();
			// X1 1d-C：投影层退役——初始帧只做桥翻译与 V2 数据面登记起点，
			// 不再写任何 db 产物。旧链"无法识别单元类型"弹窗检测住在投影层，
			// 随之降级为通用失败（known-diff 已登记，X2 手测清单核对）。
			return true;
		}
		catch (const std::exception& e)
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
				2, QString("新链初始帧翻译异常：%1").arg(e.what()), true);
			return false;
		}
		catch (...)
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
				2, QString("新链初始帧翻译未知异常"), true);
			return false;
		}
	}

	bool MxNewChainSession::projectResult(const MxdbReader::MxdbResultFrame& frame,
		const QString& frameFile, int frameIndex)
	{
		try
		{
			postbridge::FrameMetadata md = postbridge::translateFrameMetadata(frame);
			std::shared_ptr<const postbridge::MxPostModel> governing = _impl->model0;
			if (frame.sameFrame == -1 && frame.hasNewModel &&
				postbridge::hashInitialFrameContent(frame.newModel) != _impl->model0Hash)
			{
				// 内容与初始模型不同的内嵌模型才重译；全同时复用初始翻译（性能集
				// axle/rolling 101/101 帧逐位相同的实测情形，等价克隆路径数据前提）。
				// T8：重译件以 shared 持有（V2 变拓扑帧治理模型登记需要跨调用存活）
				governing = std::make_shared<const postbridge::MxPostModel>(
					postbridge::translateModel(
						frame.newModel, MxPostStruct::MeshRef{ MxPostStruct::MeshId(frameIndex + 1), 1 }));
			}
			if (_impl->model0)
			{
				// 成功帧语料积累（治理模型=重译件/初始模型别名 + 帧元数据 + 帧文件），
				// 供 makeBridgeSessionOpaque 装配桥会话与 exportFrameTable 导出帧表。
				// T1a（P4-b 稳定组）起恒积累，不看 MXR_POST_BRIDGE 开关：缺省环境的
				// 面板批也要经 findPostCorpusQuery 领 q。X1 1d-C：投影层退役后翻译
				// 成功即登记（旧链投影失败帧两侧都缺席的语义，随投影一起消亡）。
				// 值 chunks（translateFrameVariables）是投影层专用的值翻译产物，
				// 随投影退役一并删除——V2 值层按帧文件+varByte 直读。
				_impl->bridgeFrames.push_back({ frameIndex, governing, std::move(md), frameFile });
			}
			return true;
		}
		catch (const std::exception& e)
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
				2, QString("新链结果帧%1翻译异常：%2").arg(frameIndex).arg(e.what()), true);
			return false;
		}
		catch (...)
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
				2, QString("新链结果帧%1翻译未知异常").arg(frameIndex), true);
			return false;
		}
	}

	std::shared_ptr<void> MxNewChainSession::makeBridgeSessionOpaque()
	{
		if (_impl->bridgeSession)
			return _impl->bridgeSession;
		if (!_impl->model0)
			return {};
		try
		{
			// 帧文件表（PostCorpus 位置约定：frame i+1 ↔ files[i]）——
			// 失败/跳帧槽位留空路径（与 db 缺帧 1:1；空路径帧 V2 值装载 fail-soft）
			std::vector<std::filesystem::path> files;
			int maxId = 0;
			for (const auto& r : _impl->bridgeFrames)
				maxId = std::max(maxId, r.frameId);
			files.resize(static_cast<std::size_t>(maxId));
			for (const auto& r : _impl->bridgeFrames)
				files[static_cast<std::size_t>(r.frameId - 1)] =
					std::filesystem::path(r.file.toStdWString());
			// V2 语料会话（P4-b T0：postbridge::PostCorpus——直接构造，不再经渲染
			// 私有会话类型）：初始模型 + 帧文件表 + 产品线 + 逐帧治理模型/元数据登记
			//（全帧登记——与对账器同款：变拓扑帧治理模型换新，其余帧=初始模型别名）。
			// 产品线透传给值层：值层按需重开帧文件取值时按它选读器；显式 v05/v06
			// 值区是单精度且分量布局与隐式不同，隐式读器会错位取值
			auto session = std::make_shared<postbridge::PostCorpus>(
				_impl->model0, std::move(files), _impl->productLine);
			for (const auto& r : _impl->bridgeFrames)
				session->setFrameEntry(r.frameId, r.model, r.metadata);
			_impl->bridgeSession = session;
			return session;
		}
		catch (...)
		{
			// fail-soft：V2 供给失败仅意味着 v2 开关下该 db 无桥会话（分派助手
			// 回退旧绑定）；已投影完成的旧链 db 产物不受影响
			return {};
		}
	}

	// X1 1d-B：PSB FrameVariableMetadata → GUI 侧 MxFrameVarInfo（字段一一对应，	// std::string 过桥 QString；compoComplex 逐分量按位对齐进 QHash——重名分量
	// 后者覆盖，与旧链 _compoComplex QHash 同口径）
	MxFrameVarInfo toFrameVarInfo(const postbridge::FrameVariableMetadata& v)
	{
		MxFrameVarInfo info;
		info.resultType = v.resultType;
		info.varName = QString::fromStdString(v.name);
		info.varType = v.varType;
		info.varCount = static_cast<int>(v.varCount);
		info.nCompo = v.nCompo;
		info.isMag = v.isMag;
		info.varByte = v.varByte;
		for (const auto& c : v.compoNames)
			info.compoNames.append(QString::fromStdString(c));
		for (std::size_t i = 0; i < v.compoNames.size() && i < v.compoComplex.size(); ++i)
			info.compoComplex.insert(QString::fromStdString(v.compoNames[i]), v.compoComplex[i] != 0);
		for (int lc : v.layerCounts)
			info.varLayer.append(lc);
		for (const auto& ll : v.layerNames1)
		{
			QStringList names;
			for (const auto& n : ll)
				names.append(QString::fromStdString(n));
			info.varLayerNames1.append(names);
		}
		for (const auto& ln : v.layerNames)
			info.varLayerNames.append(QString::fromStdString(ln));
		return info;
	}


	void MxNewChainSession::exportFrameTable(QVector<MxFrameEntryInfo>& out) const
	{
		out.clear();
		int maxId = 0;
		for (const auto& r : _impl->bridgeFrames)
			maxId = std::max(maxId, r.frameId);
		out.resize(maxId);
		for (const auto& r : _impl->bridgeFrames)
		{
			MxFrameEntryInfo entry;
			entry.file = r.file;
			entry.caseName = QString::fromStdString(r.metadata.caseName);
			entry.frameTime = r.metadata.timeOrFreqValue;
			entry.frameNum = r.frameId;
			for (const auto& v : r.metadata.variables)
				entry.vars.append(toFrameVarInfo(v));
			out[r.frameId - 1] = std::move(entry);
		}
	}

	// X1 1d-C：集合四桶随投影层退役搬 GUI 侧——从初始帧桥模型按旧
	// MxProjector::buildSets 同款规则构建 PostSetStore（原逻辑在
	// BasicData src/PostBridge/src/MxProjector.cpp :672-728，删除点见步骤 3）：
	// 节点桶 = Region 连续下标经 nodeSourceIds 回真实号；单元桶 = Region 局部
	// 下标经各部件块 cell_ids 的 local_index→source_id 映射；边/面桶 = 旁路
	// 清单（trim/空名空成员跳过、无效成员号过滤、type 2/3 分族）。partSets 桶
	// 不建：旧投影层从不写 partSets（BasicData 全仓 setPartSets 零调用），db
	// 侧恒空，直投与旧播种在此桶逐位等价（空表）。
	std::shared_ptr<postbridge::PostSetStore> MxNewChainSession::makeSetStore() const
	{
		if (!_impl->model0 || !_impl->model0->engineering)
			return {};
		const postbridge::MxPostModel& model = *_impl->model0;
		const auto& parts = model.engineering->parts;
		if (model.engineering->blocks.size() != parts.size())
			return {}; // 桥产物自洽性（块/部件 1:1），坏输入显式失败（与旧投影层同款）

		// 单元局部下标→真实单元号 + 集合成员有效性口径（旧 buildContext 的
		// cellLocalToReal/allElemIds 子集：网格块 cell_ids ∪ 离散元 source_id ∪ 占位元 id）
		std::unordered_map<long long, int> cellLocalToReal;
		std::set<int> allElemIds;
		for (const auto& block : model.engineering->blocks)
		{
			for (const auto& se : block.cell_ids)
			{
				cellLocalToReal.emplace(static_cast<long long>(se.local_index),
					static_cast<int>(se.source_id));
				allElemIds.insert(static_cast<int>(se.source_id));
			}
		}
		if (model.engineeringObjects)
		{
			for (const auto& de : model.engineeringObjects->discrete_elements())
				allElemIds.insert(static_cast<int>(de.identity.source.source_id));
		}
		for (std::size_t i = 0; i < model.placeholderElements.size(); ++i)
			allElemIds.insert(model.placeholderElements[i].second.id);

		std::map<std::string, postbridge::PostSetStore::IdMembers> elementSets;
		std::map<std::string, postbridge::PostSetStore::IdMembers> nodeSets;
		std::map<std::string, postbridge::PostSetStore::PairMembers> faceSets;
		std::map<std::string, postbridge::PostSetStore::PairMembers> edgeSets;

		for (const auto& region : model.engineering->regions)
		{
			const std::string name = region.name;
			postbridge::PostSetStore::IdMembers ids;
			ids.reserve(region.entities.size());
			if (region.domain == MxPostStruct::EntityDomain::Point)
			{
				for (auto e : region.entities)
					ids.push_back(static_cast<int>(model.nodeSourceIds[e])); // 连续→真实号
				nodeSets[name] = std::move(ids);
			}
			else
			{
				for (auto e : region.entities)
				{
					const auto it = cellLocalToReal.find(static_cast<long long>(e));
					if (it != cellLocalToReal.end())
						ids.push_back(it->second);
				}
				elementSets[name] = std::move(ids);
			}
		}

		for (const auto& set : model.edgeAndFaceSets)
		{
			if (set.members.empty())
				continue; // 空成员整体跳过（不参与覆盖）
			QString setName = QString::fromStdString(set.name).trimmed();
			if (setName.isEmpty())
				continue;
			postbridge::PostSetStore::PairMembers members;
			members.reserve(set.members.size());
			for (const auto& member : set.members)
			{
				if (!allElemIds.count(member.globalId))
					continue; // 无效成员号过滤（旧 validElemIds 口径）
				members.emplace_back(member.globalId, member.index);
			}
			if (set.type == 3)
				faceSets[setName.toStdString()] = std::move(members);
			else if (set.type == 2)
				edgeSets[setName.toStdString()] = std::move(members);
			// 其他类型：旧链计算后静默丢弃，1:1 不存
		}

		auto store = std::make_shared<postbridge::PostSetStore>();
		store->setElementSets(std::move(elementSets));
		store->setNodeSets(std::move(nodeSets));
		store->setFaceSets(std::move(faceSets));
		store->setEdgeSets(std::move(edgeSets));
		return store;
	}

	// ---- 桥会话登记表（X1 1d-D：MXR_POST_BRIDGE 开关判读随开关拆删除） ----

namespace
{
	// 登记表（强持有：会话生命周期随登记存活——MxNewChainSession 是导入方法
	// 局部对象，导入结束即亡，弱持有=会话立即析构（首版冒烟实测踩坑）；同库
	// 重导入覆盖释放旧会话。互斥保护——导入线程 store vs GUI 线 find）。
	// X1 1c 起键=postName（QString；文件名/库名双键指向同一会话——面板拿到的
	// 名两种形态都有，双键保证任一形态可查；空名的解析见 resolveLookupName）
	std::mutex& bridgeRegistryMutex()
	{
		static std::mutex m;
		return m;
	}
	std::map<QString, std::shared_ptr<void>>& bridgeRegistry()
	{
		static std::map<QString, std::shared_ptr<void>> reg;
		return reg;
	}

	// T3c：集合存储登记表自己的互斥（与桥登记表分锁，避免嵌套）
	std::mutex& setStoreMutex()
	{
		static std::mutex m;
		return m;
	}

	// P4-b 活跃组 T3c：集合五族会话存储登记表（名键强持有 PostSetStore）。
	// 首次 findPostSetStore 时建储播种；storePostBridgeSession（mxdb 导入完成
	// 侧）清旧储，下次 find 按新导入的 db 表重播。互斥保护与桥登记表同款
	//（导入线程 store vs GUI 线 find）
	std::map<QString, std::shared_ptr<postbridge::PostSetStore>>& setStoreRegistry()
	{
		static std::map<QString, std::shared_ptr<postbridge::PostSetStore>> reg;
		return reg;
	}

	// X1 1d-B：懒读器帧表登记处（帧文件+工况/时间+变量表，名键强持有）。
	// 与桥会话登记表同生命周期：storePostBridgeSession（重导入清键）时一并
	// 清本表，storePostFrameTable 随后按新导入重登记。互斥保护同款
	//（导入线程 store vs GUI 线 find）
	std::mutex& frameTableMutex()
	{
		static std::mutex m;
		return m;
	}
	std::map<QString, std::shared_ptr<QVector<MxFrameEntryInfo>>>& frameTableRegistry()
	{
		static std::map<QString, std::shared_ptr<QVector<MxFrameEntryInfo>>> reg;
		return reg;
	}

	// ---- 结果语料的模型持有登记（retainPostResultForModel/releasePostResultsOfModel） ----
	// 一行=一个模型持有一个结果名。session 记持有时登记表里该结果的会话对象（弱
	// 引用）：释放时只移除"仍是这个对象"的条目，同名结果此后被重新导入（会话换代）
	// 时旧持有不会误删新会话。互斥保护与登记表同款；加锁顺序恒为 持有表→会话表→
	// 集合表→帧表（只有持有表锁内会再取登记表锁，不存在反向嵌套）
	struct ResultRetention
	{
		int modelDataID = -1;
		QString postName;
		std::weak_ptr<void> session;
	};

	std::mutex& retentionMutex()
	{
		static std::mutex m;
		return m;
	}

	std::vector<ResultRetention>& retentionRegistry()
	{
		static std::vector<ResultRetention> reg;
		return reg;
	}

	// find 族共用的名字解析（口径全文见头文件 findPostCorpusQuery 注释）：点名原样
	// 返回；空名换成当前模型绑定的结果名，解析不出仍为空（调用方按首条处理）。
	// 读视口状态，须在取登记表锁之前调用
	QString resolveLookupName(const QString& postName)
	{
		return postName.isEmpty() ? currentModelPostName() : postName;
	}

	// 名键查询：命中返回该条；空名（解析后仍为空）=取首条（键序最小者，单结果
	// 会话的既有口径）；无登记=_end
	template <typename MapT>
	typename MapT::iterator findByNameKey(MapT& reg, const QString& name)
	{
		if (name.isEmpty())
			return reg.begin() == reg.end() ? reg.end() : reg.begin();
		return reg.find(name);
	}

	// 移除登记表里值等于 session 的全部键（双键登记的结果两键同值），返回移除的键
	template <typename MapT>
	QStringList eraseKeysOfSession(MapT& reg, const void* session)
	{
		QStringList erased;
		for (auto it = reg.begin(); it != reg.end();)
		{
			if (it->second.get() == session)
			{
				erased.append(it->first);
				it = reg.erase(it);
			}
			else
			{
				++it;
			}
		}
		return erased;
	}

	// 释放一行持有（调用方已把它从持有表移走，并确认无其它持有行同名）：登记表里
	// 该结果名仍是持有时那个会话对象时，移除它在三张表里的条目
	void eraseRetainedSession(const ResultRetention& row)
	{
		const auto retained = row.session.lock();
		if (!retained)
			return;   // 会话对象已不在：登记表早已换代或清空
		QStringList keys;
		{
			std::lock_guard<std::mutex> lock(bridgeRegistryMutex());
			const auto it = bridgeRegistry().find(row.postName);
			if (it == bridgeRegistry().end() || it->second.get() != retained.get())
				return;   // 同名结果已被重新导入：登记表里是新会话，归它的持有者管
			keys = eraseKeysOfSession(bridgeRegistry(), retained.get());
		}
		{
			std::lock_guard<std::mutex> lock(setStoreMutex());
			for (const QString& key : keys)
				setStoreRegistry().erase(key);
		}
		{
			std::lock_guard<std::mutex> lock(frameTableMutex());
			for (const QString& key : keys)
				frameTableRegistry().erase(key);
		}
	}

	// 双键登记（文件名/库名非空且不同=两键同值；同值或空侧跳过）
	template <typename MapT, typename ValT>
	void insertDualKey(MapT& reg, const QString& postFile, const QString& postName, ValT&& value)
	{
		if (!postFile.isEmpty())
			reg[postFile] = value;
		if (!postName.isEmpty() && postName != postFile)
			reg[postName] = std::forward<ValT>(value);
	}

	void eraseDualKey(std::map<QString, std::shared_ptr<void>>& reg,
		const QString& postFile, const QString& postName)
	{
		reg.erase(postFile);
		reg.erase(postName);
	}

}

void storePostBridgeSession(const QString& postFile, const QString& postName,
	std::shared_ptr<void> session)
{
	if (session == nullptr)
		return;
	{
		std::lock_guard<std::mutex> lock(bridgeRegistryMutex());
		eraseDualKey(bridgeRegistry(), postFile, postName);
		insertDualKey(bridgeRegistry(), postFile, postName, session);
	}
	// T3c：重导入=该库的集合存储失效（新导入的集合表待重播）。 mxdb
	// 链的导入完成侧都会走到这里
	std::lock_guard<std::mutex> setLock(setStoreMutex());
	setStoreRegistry().erase(postFile);
	setStoreRegistry().erase(postName);
	// X1 1d-B：重导入同步失效懒读器帧表（storePostFrameTable 随后按新导入
	// 重登记；不清则旧帧文件路径/变量表残留会被读到）
	std::lock_guard<std::mutex> ftLock(frameTableMutex());
	frameTableRegistry().erase(postFile);
	frameTableRegistry().erase(postName);
}

std::shared_ptr<void> findPostBridgeSession(const QString& postName)
{
	// 空名解析读视口状态，须在取锁之前
	const QString name = resolveLookupName(postName);
	std::lock_guard<std::mutex> lock(bridgeRegistryMutex());
	auto it = findByNameKey(bridgeRegistry(), name);
	if (it == bridgeRegistry().end())
		return {};
	return it->second;
}

// X1 1c：q 薄壳发放面——按名直查名表（登记表现行形态=名键强持有
// postbridge::PostCorpus，static_pointer_cast 即解不透明壳——真类型由 store
// 侧唯一写入方保证）。无登记=空句柄 fail-soft。
std::shared_ptr<postbridge::PostCorpusQuery> findPostCorpusQuery(const QString& postName)
{
	auto opaque = findPostBridgeSession(postName);
	if (!opaque)
		return {};
	return std::make_shared<postbridge::PostCorpusQuery>(
		std::static_pointer_cast<postbridge::PostCorpus>(opaque));
}

// P4-b 活跃组 T3c：集合五族会话存储发放面。X1 1c 起键=postName（与桥登记表
// 同款双键+同一名字解析口径）。X1 1d-C：导入链 session-only 化后集合随导入完成侧
// 直投（MxNewChainSession::makeSetStore 从初始帧桥模型按旧投影层同款规则构建，
// storePostSetStore 入册）——旧"首次 find 经 manager 折回 db 播种"段随 db 写段
// 消亡删除。重导入失效：storePostBridgeSession 清旧储。无登记=空句柄
// fail-soft。
std::shared_ptr<postbridge::PostSetStore> findPostSetStore(const QString& postName)
{
	// 空名解析读视口状态，须在取锁之前
	const QString name = resolveLookupName(postName);
	std::lock_guard<std::mutex> lock(setStoreMutex());
	auto it = findByNameKey(setStoreRegistry(), name);
	if (it == setStoreRegistry().end())
		return {};
	return it->second;
}

// X1 1d-C：集合直投入册口——导入完成侧（mIMxdbFile1/mMxdbThread 收尾）把
// makeSetStore 的产物按库文件名/库名双键登记，与桥会话/帧表同一生命周期。
void storePostSetStore(const QString& postFile, const QString& postName,
	std::shared_ptr<postbridge::PostSetStore> store)
{
	if (store == nullptr)
		return;
	std::lock_guard<std::mutex> lock(setStoreMutex());
	insertDualKey(setStoreRegistry(), postFile, postName, std::move(store));
}

// ---- X1 1d-B：懒读器帧表登记处 ----

void storePostFrameTable(const QString& postFile, const QString& postName,
	QVector<MxFrameEntryInfo> table)
{
	if (table.isEmpty())
		return;
	auto entry = std::make_shared<QVector<MxFrameEntryInfo>>(std::move(table));
	std::lock_guard<std::mutex> lock(frameTableMutex());
	insertDualKey(frameTableRegistry(), postFile, postName, entry);
}

bool findPostFrameTable(const QString& postName, QVector<MxFrameEntryInfo>& out)
{
	// 空名解析读视口状态，须在取锁之前
	const QString name = resolveLookupName(postName);
	std::shared_ptr<QVector<MxFrameEntryInfo>> hit;
	{
		std::lock_guard<std::mutex> lock(frameTableMutex());
		auto it = findByNameKey(frameTableRegistry(), name);
		if (it == frameTableRegistry().end())
			return false;
		hit = it->second;
	}
	out = *hit;
	return true;
}

bool findPostFrameEntry(const QString& postName, int frame, MxFrameEntryInfo& out)
{
	if (frame < 1)
		return false;
	QVector<MxFrameEntryInfo> table;
	if (!findPostFrameTable(postName, table))
		return false;
	if (frame > table.size())
		return false;
	const MxFrameEntryInfo& entry = table.at(frame - 1);
	if (entry.file.isEmpty())
		return false; // 失败/跳帧槽位（db 缺帧 1:1）
	out = entry;
	return true;
}

QString currentModelPostName()
{
	// 视口状态只在带 GUI 应用的主线程上可读：无头进程（QCoreApplication 的测试/批处理）
	// 没有视口可言——此时取管理器单例还会连带创建渲染视口；读取线程里的空名查询
	// 则无从判定当前模型。两种情况都返回空，由调用方按登记表首条处理
	auto* app = QCoreApplication::instance();
	if (!qobject_cast<QApplication*>(app) || QThread::currentThread() != app->thread())
		return QString();
	auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
	if (vm == nullptr || !vm->isPostModel())
		return QString();
	// 优先当前后处理视口绑定的结果名；当前视口是未绑名的派生视口时，取模型内首个
	// 已绑定结果的后处理视口
	if (auto* current = vm->getPostRenderWidget())
	{
		const QString name = current->getPostDataName();
		if (!name.isEmpty())
			return name;
	}
	for (QWidget* sub : vm->getSubWindows())
	{
		auto* priv = vm->getViewportPrivate(sub);
		auto* rend = priv ? dynamic_cast<mxr::REBUILD_PostRend*>(priv->getRendWidget()) : nullptr;
		if (rend != nullptr && !rend->getPostDataName().isEmpty())
			return rend->getPostDataName();
	}
	return QString();
}

void retainPostResultForModel(const QString& postName, int modelDataID)
{
	if (postName.isEmpty() || modelDataID < 0)
		return;
	// 记下此刻登记表里该结果的会话对象（弱引用）：释放时只认它
	std::weak_ptr<void> session;
	{
		std::lock_guard<std::mutex> lock(bridgeRegistryMutex());
		const auto it = bridgeRegistry().find(postName);
		if (it != bridgeRegistry().end())
			session = it->second;
	}
	std::lock_guard<std::mutex> lock(retentionMutex());
	auto& reg = retentionRegistry();
	// 同模型同结果重复登记（视口逐个绑定/结果更新）只留一行
	reg.erase(std::remove_if(reg.begin(), reg.end(), [&](const ResultRetention& row)
		{ return row.modelDataID == modelDataID && row.postName == postName; }), reg.end());
	reg.push_back(ResultRetention{ modelDataID, postName, session });
}

QVector<int> postResultRetainingModelIDs()
{
	std::lock_guard<std::mutex> lock(retentionMutex());
	QVector<int> ids;
	for (const ResultRetention& row : retentionRegistry())
	{
		if (!ids.contains(row.modelDataID))
			ids.append(row.modelDataID);
	}
	return ids;
}

void releasePostResultsOfModel(int modelDataID)
{
	std::vector<ResultRetention> released;
	std::lock_guard<std::mutex> lock(retentionMutex());
	auto& reg = retentionRegistry();
	for (auto it = reg.begin(); it != reg.end();)
	{
		if (it->modelDataID == modelDataID)
		{
			released.push_back(*it);
			it = reg.erase(it);
		}
		else
		{
			++it;
		}
	}
	// 同名结果仍有其它模型持有（同文件导入多次）：登记表条目保留
	for (const ResultRetention& row : released)
	{
		const bool stillHeld = std::any_of(reg.cbegin(), reg.cend(),
			[&row](const ResultRetention& other) { return other.postName == row.postName; });
		if (!stillHeld)
			eraseRetainedSession(row);
	}
}

}
