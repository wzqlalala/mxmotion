#include "mPostBridgeAttach.h"

#include "mIMxdbFileNewChain.h"   // findPostBridgeSession（登记表）
#include "mViewportModelManager.h"   // getCVM（后处理视口枚举，只读）
#include "mViewportModel.h"          // mViewportPrivate（getRendWidget/getViewportName）
#include "mxr/data/IPostRenderDataProxy.h"   // IPostModelRenderDataProxy（updateValue 失效口）
#include "mxr/view/REBUILD_PostRend.h"     // REBUILD_PostRend 完整定义（dynamic_cast 目标类型）

// V2 桥会话真身 postbridge::PostCorpus（不透明 shared_ptr<void> 的真身；P4-b T0
// 起自渲染私有桥会话类型迁 PostSourceBridge 仓更名而来——v2 分支由此收敛直呼
// attachBridgeModel，不再经渲染私有会话类型/头过一道。经 BasicData 安装树
// PostBridge/PostCorpus.h 可见（PostBridgeProjector→PostBridge 传递）——
// 仅本 cpp 还原，助手头保持零渲染私有依赖）
#include "PostBridge/PostCorpus.h"
// T3b 值登记观察口用：经发放面（findPostCorpusQuery）构造的 q 读值族，
// 与面板消费走同一条查询路径。与 PostCorpus.h 同目录，链接面不变
//（PostCorpusQuery.cpp 已编入 PostBridge 静态库、随 PostBridgeProjector
// 进了 PostIOFiled.dll）。
#include "PostBridge/PostCorpusQuery.h"

namespace MIOFile
{
	bool attachPostModelDispatch(mxr::REBUILD_PostRender& render,
		const QString& postName, const QString& viewportName)
	{
		// X1 1d-D：MXR_POST_BRIDGE 开关拆——V2 成唯一绑定路径（old 分派体与
		// attachModel 回落随 1d-C session-only 化消亡：db 无库，折回恒空）。
		// 无登记会话（未导入/会话构建失败）=false，沿旧 attachModel 空守卫口径。
		std::shared_ptr<void> opaque = findPostBridgeSession(postName);
		if (!opaque)
			return false;
		auto corpus = std::static_pointer_cast<postbridge::PostCorpus>(opaque);
		return render.attachBridgeModel(std::move(corpus), viewportName);
	}

	// P3：当前渲染用户坐标系（进程级单值——GUI 单显示链，选择/记录变更时整体覆写）
	namespace
	{
		PostBridgeUserCoordinate g_activeUserCoordinate;
	}

	void setActivePostBridgeUserCoordinate(const PostBridgeUserCoordinate& coord)
	{
		g_activeUserCoordinate = coord;
	}

	const PostBridgeUserCoordinate& activePostBridgeUserCoordinate()
	{
		return g_activeUserCoordinate;
	}

	PostBridgeUserCoordinate qEffectiveUserCoordinate(const QString& postName,
		int frameId, const QString& csName, bool trackCoord,
		const QList<int>& trackNodeIds)
	{
		// 门：活跃定义在场且名与消费端所选一致（调用方先经 hub
		// syncActiveCoordinateToBridge 保证同步）；静态档（trackCoord=false）
		// 原样返回活跃定义
		const PostBridgeUserCoordinate& active = activePostBridgeUserCoordinate();
		if (!active.isValid() || active.name != csName || !trackCoord)
			return active;
		// 无登记会话（旧链语料）：fail-soft 回静态定义（调用方门内按静态旋转）
		std::shared_ptr<void> opaque = findPostBridgeSession(postName);
		if (!opaque)
			return active;
		auto corpus = std::static_pointer_cast<postbridge::PostCorpus>(opaque);
		postbridge::MxValueQuery::UserCoordinate def;
		def.name = active.name.toStdString();
		def.parameterization = active.parameterization;
		for (int i = 0; i < 3; ++i)
			def.origin[i] = active.origin[i];
		for (int i = 0; i < 9; ++i)
			def.axes[i] = active.axes[i];
		std::vector<int> nodes;
		nodes.reserve(static_cast<std::size_t>(trackNodeIds.size()));
		for (int id : trackNodeIds)
			nodes.push_back(id);
		const auto eff = corpus->effectiveUserCoordinate(frameId, def, true, nodes);
		PostBridgeUserCoordinate out;
		out.name = QString::fromStdString(eff.name);
		out.parameterization = eff.parameterization;
		for (int i = 0; i < 3; ++i)
			out.origin[i] = eff.origin[i];
		for (int i = 0; i < 9; ++i)
			out.axes[i] = eff.axes[i];
		return out;
	}

	void registerPostBridgeValueSelection(const QString& postName,
		int frameId, const QString& var, const QString& compo, const QString& layer,
		const QString& complexPart, int varType, const QString& coordinateName,
		bool useCornerData, bool trackCoord, const QList<int>& trackNodeIds, bool planish)
	{
		// T3b（P4-b 稳定组）值登记恒化：不再看 MXR_POST_BRIDGE 开关，只保留
		// "登记表里有该库的会话"一个条件。原因：T1a 把会话登记恒化后，测量
		// 工具/结果路径这些已迁面板从 q（findPostCorpusQuery 发放的只读查询
		// 句柄）取数，而 q 的值族读的是"当前登记的值选择"——也就是本函数写进
		// corpus 的那份。如果登记只在 v2 开关下生效，缺省环境（没设
		// MXR_POST_BRIDGE）的 corpus 里就没有任何值选择，q.value() 恒为空，面板
		// 的值族功能（结果探针、路径曲线）在缺省环境必失败，而旧链在缺省环境
		// 是能成功的。登记本身只是把帧号、变量名、分量写进 corpus 里的一张登记
		// 表（setResultVariable），旧渲染不读这张表，缺省环境无人消费时代价只是
		// 一小块内存；值装载仍是查询时才发生（惰性读文件），登记动作本身不触发
		// 任何文件读取。无登记会话（旧库等未走新链导入的库、会话构建失败）时
		// db 旧值面照常可用，早退口径不变。
		std::shared_ptr<void> opaque = findPostBridgeSession(postName);
		if (!opaque)
			return;   // 无登记会话：old/单文件链，db 旧值面照常可用
		auto corpus = std::static_pointer_cast<postbridge::PostCorpus>(opaque);
		postbridge::PostCorpus::ValueSelection sel;
		sel.variable = var.toStdString();
		sel.component = compo.toStdString();
		sel.layer = layer.toStdString();
		sel.complexPart = complexPart.toStdString();
		sel.varType = varType;
		// 云图角点态（2026-11-21"使用角点数据"接入）：GUI 门控保证仅角点变量
		//（Stress(N)/Strain(N)）可置位——值装载走双层口、frameResultType 报 2
		sel.useCornerData = useCornerData;
		// 跟踪坐标系（2026-11-21"使用跟踪坐标"）：GUI 门控保证仅自定义直角系
		// 置位（值层第二道守卫再拦柱/球）；节点集空=全模型（部件范围=全部语义）
		sel.trackCoord = trackCoord;
		sel.trackNodeIds.reserve(static_cast<std::size_t>(trackNodeIds.size()));
		for (int id : trackNodeIds)
			sel.trackNodeIds.push_back(id);
		// 云图磨平态（2026-11-25"简单磨平"）：随登记进值层——单元域值的节点平均与
		// 帧结果类型切换都在 PostCorpus 内按本标志分派
		sel.planish = planish;
		// P3 坐标系维度：名非 Global/空 → 登记名 + 活跃用户系定义随行（名匹配时；
		// 未携带定义 → 值层按名回落文件坐标系目录）
		const std::string csName = coordinateName.toStdString();
		if (!csName.empty() && csName != "Global")
		{
			sel.coordinateSystem = csName;
			const PostBridgeUserCoordinate& active = activePostBridgeUserCoordinate();
			if (active.isValid() && active.name == coordinateName)
			{
				sel.userCoordinate.name = csName;
				sel.userCoordinate.parameterization = active.parameterization;
				for (int i = 0; i < 3; ++i)
					sel.userCoordinate.origin[i] = active.origin[i];
				for (int i = 0; i < 9; ++i)
					sel.userCoordinate.axes[i] = active.axes[i];
			}
		}
		corpus->setResultVariable(frameId, sel);
	}

	void invalidatePostRenderValueCaches(const QString& postName, int frame)
	{
		// G1 c5（R1 concern1）：readCloudData 换变量重登记后，已构造的 V2 帧代理
		// 值缓存（minmax/等值快照/逐节点值通道）不会自动失效——旧桥渲染读 db
		// 值面恒新，V2 侧无此触发会短暂渲染旧变量的值域。这里按库名找到消费该
		// 库的全部后处理视口（多视口绑同一库时逐个失效），对该帧代理调
		// updateValue：纯缓存失效+下次查询惰性重读（渲染侧 V2 实现注释），
		// 不触发重绘，幂等可重复。云图重绘主链（slot_showCloud 读数后段）本就
		// 调过一次，此处覆盖的是绕过主链的 readCloudData 调用面（查询/导出等
		// 换登记场景）。frameProxy 按帧惰性构造，未构造过的帧无缓存可失效，
		// 空指针跳过即可。
		const QList<QWidget*> subs = getCVM->getSubWindows();
		for (QWidget* w : subs)
		{
			auto* priv = getCVM->getViewportPrivate(w);
			if (priv == nullptr)
				continue;
			auto* rend = dynamic_cast<mxr::REBUILD_PostRend*>(priv->getRendWidget());
			if (rend == nullptr || rend->getPostDataName() != postName)
				continue;
			auto postRender = rend->getPostRender();
			if (postRender == nullptr)
				continue;
			mxr::PostFrameDataProxy* proxy = postRender->frameProxy(frame);
			if (proxy == nullptr)
				continue;
			mxr::IPostModelRenderDataProxy* modelProxy =
				dynamic_cast<mxr::IPostModelRenderDataProxy*>(proxy->getModelRenderDataProxy());
			if (modelProxy != nullptr)
				modelProxy->updateValue();
		}
	}

	int postBridgeValueProbe(const QString& postName)
	{
		// T3b 值登记观察口（永久检测点，MxdbShadowDriver 的 T8 行消费）：先走
		// 生产登记路径 registerPostBridgeValueSelection（在末帧附近挑一个能装载
		// 的普通结果变量登记），再经发放面取 q 读该帧值表。返回装载出的值行数，
		// 0 = 未观察到值（无会话 / 语料没有可装载变量 / 登记或装载链断了）。
		// 变量挑选规则照对账器值填充器（ScenarioRunner t9FillFrameValues 同款）：
		// 只取 resultType==0 的通用云图变量，跳过 Stress(N)/Strain(N) 角点变量
		//（GUI 专用路径），位移族放第二遍兜底；从末帧逐帧向前找，末帧只有特殊
		// 变量（如刚性墙位置）的语料也能命中。会话直取而不走 postBridgeCorpusOf
		//——那面带 v2 开关门，缺省环境恒返回空，与本观察口"缺省环境也要值能
		// 装载"的命题相悖；q 的取法与面板一致（findPostCorpusQuery 发放面）。
		std::shared_ptr<void> opaque = findPostBridgeSession(postName);
		if (!opaque)
			return 0;
		auto corpus = std::static_pointer_cast<postbridge::PostCorpus>(opaque);
		std::shared_ptr<postbridge::PostCorpusQuery> q = findPostCorpusQuery(postName);
		if (!q || !q->valid())
			return 0;
		const int last = corpus->frameCount();
		for (int pass = 0; pass < 2; ++pass)
		{
			const bool allowDisplacement = (pass == 1);
			for (int frame = last; frame >= 1; --frame)
			{
				const postbridge::FrameMetadata* md = corpus->metadataFor(frame);
				if (md == nullptr)
					continue;
				for (const auto& v : md->variables)
				{
					if (v.resultType != 0)
						continue;   // 特殊/载荷变量不在通用云图填充面
					if (v.name == "Stress(N)" || v.name == "Strain(N)")
						continue;   // 角点变量走 GUI 专用路径（对账器同款跳过）
					const bool isDisp = v.name.find("Displacement") != std::string::npos
						|| v.name.find("displacement") != std::string::npos;
					if (isDisp && !allowDisplacement)
						continue;   // 第一遍只试普通变量，位移族留兜底
					QString compo;
					for (const auto& c : v.compoNames)
					{
						if (!c.empty())
						{
							compo = QString::fromStdString(c);
							break;
						}
					}
					if (compo.isEmpty())
						continue;
					registerPostBridgeValueSelection(postName, frame,
						QString::fromStdString(v.name), compo, QString(), QString(),
						v.varType);
					// 登记后读值：行数>0 即"登记生效且值装载成功"
					const int rows = static_cast<int>(q->value(frame).rows().size());
					if (rows > 0)
						return rows;
					// 该变量装载失败（如文件缺该变量行）：换下一个候选继续试
				}
			}
		}
		return 0;
	}

	std::shared_ptr<postbridge::PostCorpus> postBridgeCorpusOf(const QString& postName)
	{
		// X1 1d-D：MXR_POST_BRIDGE 开关拆——取会话不再看开关（原双条件的 v2 门
		// 随开关退役删除；镜像登记的恒化代价论证见 T3b，消费方活跃组已全部在
		// corpus 侧）。无登记会话返回 nullptr，调用方跳过镜像即可。
		std::shared_ptr<void> opaque = findPostBridgeSession(postName);
		if (!opaque)
			return nullptr;
		return std::static_pointer_cast<postbridge::PostCorpus>(opaque);
	}

	QHash<int, QHash<int, double>> qEleNodeResultDataByFrameID(
		const QString& postName, int frame)
	{
		// q 就绪门：v1.5 登记态读回拿当前变量/分量。登记与 db 表同源同步的
		// 依据：单元面值链（readCloudData 四参重载）尾部成对双写——db 表
		//（setComponeValues flag==2）与 corpus 登记（registerPostBridgeValueSelection）
		// 同一次调用先后脚落库，两侧恒指同一次读取；其余链（标量变量等）登记
		// 的是非角点变量名，elementNodeAt 对非角点如实空，自然回落 db。
		const auto q = findPostCorpusQuery(postName);
		if (q && q->valid())
		{
			postbridge::PostCorpusQuery::ValueSelectionEntry sel;
			if (q->valueSelectionFor(frame, sel)
				&& sel.layer.empty() && sel.complexPart.empty())
			{
				// 空表=未命中（非角点/派生帧/变量不在该帧/分量不在表/读失败），
				// 按裁定⑦空处理（X1 1d-D：db 回落随 PostData 退役删除——三族角
				// 点语料断服对策=空表+X2 语料复核在案）
				const auto rows = q->elementNodeAt(frame, sel.variable, sel.component);
				if (!rows.empty())
				{
					QHash<int, QHash<int, double>> table;
					table.reserve(static_cast<int>(rows.size()));
					for (const auto& outer : rows)
					{
						QHash<int, double> inner;
						inner.reserve(static_cast<int>(outer.second.size()));
						for (const auto& kv : outer.second)
							inner.insert(kv.first, kv.second);
						table.insert(outer.first, inner);
					}
					return table;
				}
			}
		}
			return QHash<int, QHash<int, double>>();
	}

	bool qElementNodeCapable(const QString& postName, int frame, const QString& var)
	{
		// 云图"使用角点数据"能力探测（2026-11-21 门控增）：结构半边零文件 IO，
		// q 空/帧越界/派生帧/非角点服务面=false（语义见头注）
		const auto q = findPostCorpusQuery(postName);
		return q && q->valid() && q->elementNodeCapable(frame, var.toStdString());
	}

	// ---- 单元级显隐写族分派（X0）----

	namespace
	{
	// 分派共用段：按名枚举消费该库的全部后处理视口，把各视口的渲染会话
	// 逐个交给回调。X1 1d-D 起 db 折回消亡：视口名直比传入名（后处理视口
	// 创建时写入的登记名就是查库用的那个名字）。
	template <typename Fn>
	void forEachPostViewportOf(const QString& postName, Fn&& fn)
	{
		const QList<QWidget*> subs = getCVM->getSubWindows();
			for (QWidget* w : subs)
			{
				auto* priv = getCVM->getViewportPrivate(w);
				if (priv == nullptr)
					continue;
				auto* rend = dynamic_cast<mxr::REBUILD_PostRend*>(priv->getRendWidget());
				if (rend == nullptr)
					continue;
				const QString viewName = rend->getPostDataName();
				if (viewName != postName)
					continue;
				auto postRender = rend->getPostRender();
				if (postRender == nullptr)
					continue;
				fn(*postRender);
			}
		}

		// 帧代理到编辑口的取法：编辑口挂在查询子代理上（V2 查询代理返回自身，
		// 不支持编辑的代理返回空），空则跳过该代理
		mxr::IPostPartStateEditor* editorOf(mxr::PostFrameDataProxy* proxy)
		{
			auto* query = proxy->getRendQueryDataProxy();
			return query != nullptr ? query->partStateEditor() : nullptr;
		}
	}

	bool postBridgeElementEditsV2(const QString& postName)
	{
		// 与写族分派共用 postBridgeCorpusOf 的判活（X1 1d-D 起开关拆=会话
		// 在登记表单条件），门侧判读与实际写径由此保证永远同侧，不会出现
		// 门判 V2 而写仍落 db 的劈叉。
		return postBridgeCorpusOf(postName) != nullptr;
	}

	void setPostEleVisualDispatch(const QString& postName,
		const QString& viewportName, int partId, const QList<int>& eleIds, bool visible)
	{
		auto corpus = postBridgeCorpusOf(postName);
		if (corpus)
		{
			// 2026-11-23 切帧恢复根治：库级写改走会话权威账本三路（落账+全部
			// 在册代理扇出+新装帧构造期重放）。原逐帧直写只覆盖写时已物化的帧，
			// 未物化/被驻留预算逐出后重装的帧构造期全显复活（用户实测：隐藏
			// 其他→下一帧模型恢复）；账本口写后派生缓存失效由代理写口自理，
			// 调用方原有 ImportOperate/UpdateMinMax 链触发重绘
			std::set<int> eleRids(eleIds.cbegin(), eleIds.cend());
			forEachPostViewportOf(postName,
				[&](mxr::REBUILD_PostRender& postRender) {
					postRender.setElementsVisible(partId, eleRids, visible);
				});
			return;
		}
		// X1 1d-D：db 回落随 session-only 化删除（db 无库，写径唯一=V2 编辑口）
	}

	void setPostAllEleShowDispatch(const QString& postName,
		const QString& viewportName)
	{
		auto corpus = postBridgeCorpusOf(postName);
		if (corpus)
		{
			// 2026-11-23 切帧恢复根治：全显=会话账本清账+在册代理扇出（新装帧
			// 不再被旧账本复活隐藏），同批量口三路
			forEachPostViewportOf(postName,
				[&](mxr::REBUILD_PostRender& postRender) {
					postRender.setAllElementsShown();
				});
			return;
		}
		// X1 1d-D：db 回落随 session-only 化删除
	}

	void setPostEleReserveShowDispatch(const QString& postName,
		const QString& viewportName)
	{
		auto corpus = postBridgeCorpusOf(postName);
		if (corpus)
		{
			// 2026-11-23 切帧恢复根治：反选=会话在册代理各自补集翻转后回读
			// 重建权威账本（新装帧按账本保持反选结果），同批量口三路
			forEachPostViewportOf(postName,
				[&](mxr::REBUILD_PostRender& postRender) {
					postRender.setElementsReserveShown();
				});
			return;
		}
		// X1 1d-D：db 回落随 session-only 化删除
	}

	void setPostFrameEleVisualDispatch(const QString& postName,
		const QString& viewportName, int frame, int partId, int eleId, bool visible)
	{
		auto corpus = postBridgeCorpusOf(postName);
		if (corpus)
		{
			// 单帧写只动调用方指定的那个帧号（旧链 modelData 直写就是单帧语义），
			// 该帧代理未物化的视口跳过。注意不入会话权威账本（账本只有库级口
			// 三路维护）：该帧被驻留预算逐出重装后此帧级写随代理全显态一起消失
			//——单帧语义的自然结果，非回归；当前无 GUI 消费
			forEachPostViewportOf(postName,
				[&](mxr::REBUILD_PostRender& postRender) {
					auto* proxy = postRender.frameProxy(frame);
					if (proxy == nullptr)
						return;
					auto* editor = editorOf(proxy);
					if (editor != nullptr)
						editor->setElementsVisible(partId, std::set<int>{ eleId }, visible);
				});
			return;
		}
		// X1 1d-D：db 回落随 session-only 化删除（写径唯一=V2 编辑口）
	}

	void setPostFrameAllEleShowDispatch(const QString& postName,
		const QString& viewportName, int frame)
	{
		auto corpus = postBridgeCorpusOf(postName);
		if (corpus)
		{
			forEachPostViewportOf(postName,
				[&](mxr::REBUILD_PostRender& postRender) {
					auto* proxy = postRender.frameProxy(frame);
					if (proxy == nullptr)
						return;
					auto* editor = editorOf(proxy);
					if (editor != nullptr)
						editor->setAllElementsShown();
				});
			return;
		}
		// X1 1d-D：db 回落随 session-only 化删除
	}

	void setPostFrameEleReserveShowDispatch(const QString& postName,
		const QString& viewportName, int frame)
	{
		auto corpus = postBridgeCorpusOf(postName);
		if (corpus)
		{
			forEachPostViewportOf(postName,
				[&](mxr::REBUILD_PostRender& postRender) {
					auto* proxy = postRender.frameProxy(frame);
					if (proxy == nullptr)
						return;
					auto* editor = editorOf(proxy);
					if (editor != nullptr)
						editor->setElementsReserveShown();
				});
			return;
		}
		// X1 1d-D：db 回落随 session-only 化删除
	}
}
