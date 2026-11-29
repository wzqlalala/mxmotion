#include "mPostDerivedCaseEngine.h"
#include "mPostDerivedCaseStore.h"

#include <QCoreApplication>
#include <QHash>
#include <QMessageBox>
#include <QMap>
#include <QProgressDialog>
#include <QSet>

#include <algorithm>
#include <utility>
#include <vector>

#include "mGlobalSignals.h"
#include "mAppConfiguration.h"
#include "mPostBridgeAttach.h"   // invalidatePostRenderValueCaches（读数后恢复源帧登记用）

//BasicData
#include "mIMxdbFile1.h"
// q 工况分组/帧显示名（帧名反查与工况名表，PostWindow 模块共享件）
#include "mPostCorpusUiHelpers.h"
// corpus 独立桥（X1 件2 后重接）：物化/读数都走桥会话——corpus 真身经
// findPostBridgeSession 名键领取（不走 postBridgeCorpusOf：那面带 v2 开关门，
// 缺省环境恒返回空，唯一物化落点不能被门住），q 查询面经 findPostCorpusQuery
// 发放（值读回与显示链同径）
#include "mIMxdbFileNewChain.h"
#include "PostBridge/PostCorpus.h"
#include "PostBridge/PostCorpusQuery.h"
using namespace PostData;


using namespace MxFunctions;
using namespace MIOFile;

namespace
{
	//读数失败统一落输出窗口（文案口径对齐线性叠加 reportLinearReadFailure；
	//"派生工况"通用于步序列/包络）
	void reportDerivedReadFailure(int frame, const QString& varstr, const QString& compostr,
		const QString& postPathName)
	{
		const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
		mGlobalSignals::getInstance()->outputMessageSig(2,
			isChinese ? QStringLiteral("派生工况读取结果分量失败：帧%1，变量%2，分量%3（%4）")
								.arg(frame).arg(varstr).arg(compostr).arg(postPathName)
						  : QStringLiteral("Failed to read result component for the derived case: frame %1, variable %2, component %3 (%4)")
								.arg(frame).arg(varstr).arg(compostr).arg(postPathName),
			true);
	}

	/*
	* corpus 独立桥会话：corpus 真身（物化）+ q 查询面（读回）双句柄。
	* 名键领取，见文件头注。无登记会话/q 无效 = invalid，调用方按
	* "生成上下文无效"拒绝（未走新链导入的结果无从物化）。
	*/
	struct BridgeSession
	{
		std::shared_ptr<postbridge::PostCorpus> corpus;
		std::shared_ptr<postbridge::PostCorpusQuery> q;
		bool valid() const { return corpus != nullptr && q && q->valid(); }
	};

	BridgeSession bridgeSessionOf(const QString& postName)
	{
		BridgeSession out;
		const std::shared_ptr<void> opaque = MIOFile::findPostBridgeSession(postName);
		if (!opaque)
			return out;
		out.corpus = std::static_pointer_cast<postbridge::PostCorpus>(opaque);
		out.q = MIOFile::findPostCorpusQuery(postName);
		return out;
	}

	//分析工况名表（qCaseGroups 只收文件帧——对齐旧 getAllCaseNames 不枚举
	//派生工况的口径，派生工况重名预检只对分析工况做）
	QStringList nativeCaseNames(const postbridge::PostCorpusQuery& q)
	{
		QStringList cases;
		for (const auto& g : PostWindow::qCaseGroups(q))
			cases << g.first;
		return cases;
	}

	/*
	* 帧名文本→帧号：工况分组内帧显示名前缀（=帧名）比对（q3FrameNumByCase-
	* FrameName 同径）。来源行帧列是"工况内 1 起序号"帧名（面板按同一规则生成），
	* 展开产物只含原生来源（文件帧），qCaseGroups 帧表即全部候选。查无=-1。
	*/
	int frameIdByCaseAndFrameName(const postbridge::PostCorpusQuery& q,
		const QString& caseName, const QString& frameName)
	{
		for (const auto& g : PostWindow::qCaseGroups(q))
		{
			if (g.first != caseName)
				continue;
			for (int f : g.second)
			{
				if (PostWindow::qFrameDisplayName(q, f).section(':', 0, 0) == frameName)
					return f;
			}
		}
		return -1;
	}

	//帧时间（元数据缺帧=0.0，q3FrameTime 同口径；派生帧元数据时间由物化方携带）
	double frameTimeOf(const postbridge::PostCorpusQuery& q, int frame)
	{
		const postbridge::FrameMetadata* md = q.frames().metadata(frame);
		return (md != nullptr) ? md->timeOrFreqValue : 0.0;
	}

	/*
	* 登记值面读回（readSourceFrame 成功后调用——readCloudData 尾部已把该帧
	* 值选择登记进 corpus，q.value 惰性装载与显示链同径同值）：rows→QHash；
	* varType 出参=装载值域（0 节点连续号/1 单元真实号；未装载=-1）。
	*/
	QHash<int, double> registeredFrameValues(const postbridge::PostCorpusQuery& q,
		int frameId, int* varType)
	{
		const auto view = q.value(frameId);
		if (varType != nullptr)
			*varType = view.varType();
		QHash<int, double> values;
		for (const auto& row : view.rows())
			values.insert(row.first, double(row.second));
		return values;
	}

	/*
	* 物化派生帧（corpus 唯一落点）+ 值选择同登记。变量身份两级存储（2026-11-20
	* 拆分：此前登记"var compo"合成名，派生工况变量下拉出现合成名挤掉分量级、
	* 级联恢复查不到旧变量名落 SolidColor）：元数据变量名=var（变量下拉可见）
	* +compoNames=[compo]（分量下拉可见）；值块 variable=var+component=compo
	*（valuesFor 派生帧分流两级匹配装值）；值选择 variable=var+component=compo
	*（显示链守卫两侧各自按 expectedResultVarName 规则合成对比，拼名仅对比约定
	* 非存储格式）。极值不传——DerivedFrameValues 缺省 {0,0}，corpus 在
	* appendDerivedFrame 内按 rows 现算覆写（恒 {min,max} 规范序）。返回新帧号
	*（源帧无效=-1）。
	* 位移随物化登记（步序列动画变形修复，2026-11-20）：displacement 非空时经
	* setDerivedDisplacement 写入会话位移缓存（调用方给"源帧位移×缩放"等终值
	*——步序列逐源帧×系数/线性叠加Σ比例/包络·标量取几何源帧原值），渲染实例
	* 据此逐帧变形；空/_null=不登记（源帧无位移，派生帧零位移如实）。
	*/
/*
* 物化的一个值块（2026-11-25 一帧多块）：value 带身份（变量+分量）、取值层名/
* 复部模式（只记录，显示链据此提示"切层/切复部不生效"）、域类型与值行；
* entry=来源帧的同名变量条目，整拷进派生帧元数据。
*/
struct MaterializedBlock
{
	postbridge::PostCorpus::DerivedFrameValues value;
	const postbridge::FrameVariableMetadata* entry = nullptr;
};

/*
* 物化派生帧（corpus 唯一落点）+ 值选择同登记。变量身份两级存储（2026-11-20
* 拆分：此前登记"var compo"合成名，派生工况变量下拉出现合成名挤掉分量级、
* 级联恢复查不到旧变量名落 SolidColor）：元数据变量名=var（变量下拉可见）
* +compoNames=[compo]（分量下拉可见）；值块 variable=var+component=compo
*（valuesFor 派生帧分流两级匹配装值）；值选择 variable=var+component=compo
*（显示链守卫两侧各自按 expectedResultVarName 规则合成对比，拼名仅对比约定
* 非存储格式）。
* 2026-11-25 起收块列表（线性叠加/包络全变量物化，一帧多块）：派生帧元数据
* 每个有块的变量一条——entry 非空时整拷来源帧条目（域类型/isMag/分量表/层表/
* 复数表照源），只保留有块的变量；entry 空（步序列/标量运算的单块调用）按
* var/varType 现造一条、分量下拉只放物化分量（其它分量无数据，不给选）。
* 值选择登记=selectedVar/selectedCompo（云图当前变量），生成后云图首次切到
* 派生工况显示的就是它。极值不传——DerivedFrameValues 缺省 {0,0}，corpus 在
* appendDerivedFrame 内按各块 rows 现算覆写（恒 {min,max} 规范序）。
* 位移随物化登记（步序列动画变形修复，2026-11-20）：displacement 非空时经
* setDerivedDisplacement 写入会话位移缓存（调用方给"源帧位移×缩放"等终值
*——步序列逐源帧×系数/线性叠加Σ比例/包络·标量取几何源帧原值），渲染实例
* 据此逐帧变形；空/_null=不登记（源帧无位移，派生帧零位移如实）。返回新帧号
*（源帧无效=-1）。
*/
int appendDerivedBlocks(const std::shared_ptr<postbridge::PostCorpus>& corpus,
	const QString& caseName, int geometrySourceFrame, double frameTime,
	const QList<MaterializedBlock>& blocks, const QString& selectedVar, const QString& selectedCompo,
	const std::vector<MxPostStruct::Vec3>* displacement = nullptr)
{
	postbridge::FrameMetadata md;
	md.timeOrFreqValue = frameTime;
	md.caseName = caseName.toStdString();	//corpus 内部还会用 caseName 参数覆写（工况名单源），显式填只为可读
	QStringList listed;
	std::vector<postbridge::PostCorpus::DerivedFrameValues> vals;
	vals.reserve(static_cast<std::size_t>(blocks.size()));
	int selectedVarType = blocks.isEmpty() ? 0 : blocks.first().value.varType;
	for (const MaterializedBlock& block : blocks)
	{
		const QString var = QString::fromStdString(block.value.variable);
		if (!listed.contains(var))
		{
			listed << var;
			if (block.entry != nullptr)
				md.variables.push_back(*block.entry);
			else
			{
				postbridge::FrameVariableMetadata vm;
				vm.name = block.value.variable;
				vm.varType = block.value.varType;
				if (!block.value.component.empty())
					vm.compoNames = { block.value.component };
				md.variables.push_back(vm);
			}
		}
		if (block.value.variable == selectedVar.trimmed().toStdString()
			&& block.value.component == selectedCompo.trimmed().toStdString())
			selectedVarType = block.value.varType;
		vals.push_back(block.value);
	}

	const int newFrameId = corpus->appendDerivedFrame(caseName.toStdString(),
		geometrySourceFrame, std::move(md), std::move(vals));
	if (newFrameId >= 0)
	{
		postbridge::PostCorpus::ValueSelection sel;
		sel.variable = selectedVar.trimmed().toStdString();
		sel.component = selectedCompo.trimmed().toStdString();
		sel.varType = selectedVarType;
		corpus->setResultVariable(newFrameId, sel);
		if (displacement != nullptr && !displacement->empty())
			corpus->setDerivedDisplacement(newFrameId, *displacement);
	}
	return newFrameId;
}

//单块物化（步序列/标量运算在用）：包一层转多块
int appendDerivedValues(const std::shared_ptr<postbridge::PostCorpus>& corpus,
	const QString& caseName, int geometrySourceFrame, double frameTime,
	const QString& var, const QString& compo, int varType,
	const QHash<int, double>& values,
	const std::vector<MxPostStruct::Vec3>* displacement = nullptr)
{
	MaterializedBlock block;
	block.value.variable = var.trimmed().toStdString();
	block.value.component = compo.trimmed().toStdString();
	block.value.varType = varType;
	block.value.rows.reserve(static_cast<std::size_t>(values.size()));
	for (auto it = values.constBegin(); it != values.constEnd(); ++it)
		block.value.rows.emplace_back(it.key(), static_cast<float>(it.value()));
	return appendDerivedBlocks(corpus, caseName, geometrySourceFrame, frameTime,
		QList<MaterializedBlock>{block}, var, compo, displacement);
}
	using PostWindow::DerivedCaseDefinition;
	using PostWindow::DerivedSourceRow;
	using PostWindow::DerivedCaseKind;
	using PostWindow::mPostDerivedCaseEngine;
	using PostWindow::mPostDerivedCaseStore;
using VariableTarget = mPostDerivedCaseEngine::VariableTarget;
using GenerateContext = mPostDerivedCaseEngine::GenerateContext;
using GenerateReport = mPostDerivedCaseEngine::GenerateReport;

	//来源行解析产物：定义的一行来源 = 一个可读帧 + 该行的系数
	struct ResolvedSource
	{
		int frameId = 0;
		double scale = 1.0;
		bool isDerived = false;
	};

	const DerivedCaseDefinition* defById(const QList<DerivedCaseDefinition>& defs, int id)
	{
		for (const DerivedCaseDefinition& def : defs)
		{
			if (def.id == id)
				return &def;
		}
		return nullptr;
	}

	/*
	* 工况名下的活跃派生帧，帧号升序。派生帧按生成序发放帧号，生成序即定义行序，
	* 所以第 k 个帧对应被引用定义的第 k 行。
	*/
	QList<int> aliveDerivedFrames(const postbridge::PostCorpusQuery& q, const QString& caseName)
	{
		QList<int> frames;
		for (int f : q.frames().ids())
		{
			if (!q.isDerivedFrame(f))
				continue;
			const postbridge::FrameMetadata* md = q.frames().metadata(f);
			if (md != nullptr && QString::fromStdString(md->caseName) == caseName)
				frames.append(f);
		}
		std::sort(frames.begin(), frames.end());
		return frames;
	}

/*
* 读数后恢复源帧的值选择登记。引擎逐目标读源帧，每次 readCloudData 都把该帧
* 登记的变量改写成刚读的目标；不恢复的话，云图、测量这些读"当前登记选择"的
* 面板在下次重读之前会读到别的变量。只恢复生成前已有登记的帧；恢复后失效
* 渲染侧该帧的值缓存，显示按恢复后的变量重读。
*/
class SelectionSnapshot
{
public:
	SelectionSnapshot(std::shared_ptr<postbridge::PostCorpus> corpus, const QString& postName)
		: _corpus(std::move(corpus)), _postName(postName) {}
	SelectionSnapshot(const SelectionSnapshot&) = delete;
	SelectionSnapshot& operator=(const SelectionSnapshot&) = delete;
	~SelectionSnapshot()
	{
		for (auto it = _saved.constBegin(); it != _saved.constEnd(); ++it)
		{
			_corpus->setResultVariable(it.key(), it.value());
			MIOFile::invalidatePostRenderValueCaches(_postName, it.key());
		}
	}
	//读这一帧之前调用：记下它当前的登记（只记第一次）
	void take(int frameId)
	{
		if (_saved.contains(frameId))
			return;
		const postbridge::PostCorpus::ValueSelection* sel = _corpus->valueSelectionFor(frameId);
		if (sel != nullptr)
			_saved.insert(frameId, *sel);
	}
private:
	std::shared_ptr<postbridge::PostCorpus> _corpus;
	QString _postName;
	QHash<int, postbridge::PostCorpus::ValueSelection> _saved;
};

/*
* 本会话内已探测过"读不出来"的目标（结果会话+变量+分量）。读不出来的目标多半是
* 值层不支持按需读值的单元变量，每试一次都要把它的整段数据走一遍（大文件上
* 一次几秒到几十秒）；同一段结果数据内这个结论不会变——记下来，后续生成的
* 目标探测与依赖新鲜度探测都不再重试。键带会话对象地址：重新导入建了新的
* corpus，旧结论自然失效。
*/
QHash<QString, QSet<QString>>& unreadableTargets()
{
	static QHash<QString, QSet<QString>> cache;
	return cache;
}

QString unreadableKey(const void* corpus, const QString& postName)
{
	return QString::number(reinterpret_cast<quintptr>(corpus), 16) + QLatin1Char('|') + postName;
}

bool isKnownUnreadable(const void* corpus, const QString& postName, const VariableTarget& t)
{
	const auto found = unreadableTargets().constFind(unreadableKey(corpus, postName));
	return found != unreadableTargets().constEnd()
		&& found->contains(t.var.trimmed() + QLatin1Char('|') + t.compo.trimmed());
}

void markUnreadable(const void* corpus, const QString& postName, const VariableTarget& t)
{
	unreadableTargets()[unreadableKey(corpus, postName)].insert(t.var.trimmed() + QLatin1Char('|') + t.compo.trimmed());
}

//云图当前变量对应的目标：步序列/标量运算的物化目标，也是全变量生成里"读不出来
//仍然整体失败"的那一个
VariableTarget primaryTarget(const mPostDerivedCaseEngine::GenerateContext& ctx)
{
	VariableTarget t;
	t.var = ctx.var;
	t.compo = ctx.compo;
	t.layer = ctx.layer;
	t.complexMode = ctx.complexMode;
	return t;
}

//两个目标是同一块（变量+分量相等，去首尾空白比对）
bool sameTarget(const VariableTarget& a, const VariableTarget& b)
{
	return a.var.trimmed() == b.var.trimmed() && a.compo.trimmed() == b.compo.trimmed();
}

/*
* 派生帧值块按目标身份读回（2026-11-25 一帧多块：corpus 侧按变量+分量查块，
* 分量相等优先、查无回落分量为空的块）。该帧没有这一块就返回 false——被引用
* 工况要按这个变量重新生成才能提供。
*/
bool derivedBlockOf(const std::shared_ptr<postbridge::PostCorpus>& corpus, int frameId,
	const QString& var, const QString& compo, QHash<int, double>* values, int* varType)
{
	const postbridge::PostCorpus::DerivedFrameValues* block =
		corpus->derivedValuesFor(frameId, var.trimmed().toStdString(), compo.trimmed().toStdString());
	if (block == nullptr)
		return false;
	if (values != nullptr)
		for (const auto& row : block->rows)
			values->insert(row.first, double(row.second));
	if (varType != nullptr)
		*varType = block->varType;
	return true;
}

//依赖应有的帧数：步序列每行一帧，线性叠加/包络单帧
int expectedFrameCount(const DerivedCaseDefinition& def)
{
	return def.kind == DerivedCaseKind::Steps ? def.rows.size() : 1;
}

//原生来源行的帧号（不触发依赖预生成）；定义见来源解析段
int nativeFrameIdOf(const DerivedSourceRow& row, const postbridge::PostCorpusQuery& q,
	const postbridge::PostCorpus& corpus);

/*
* 依赖已按要的变量生成：帧数对得上，且每个帧对每个"读得出来"的目标都有块。
* 帧上缺块时，先在该依赖自己的原生来源帧上探测一次这个目标——读得出来才算
* 不新鲜；读不出来的目标它生成多少遍也不会有（元数据里有、显示链却读不了的
* 特殊变量），不算它不新鲜，免得每次生成引用方都把依赖重算一遍。
* 步序列帧只有云图当前变量一块，对它只查这一个目标。
*/
bool dependencyFresh(const std::shared_ptr<postbridge::PostCorpus>& corpus,
	const postbridge::PostCorpusQuery& q, const DerivedCaseDefinition& def,
	const mPostDerivedCaseEngine::GenerateContext& ctx, const QList<VariableTarget>& wanted)
{
	const QList<int> frames = aliveDerivedFrames(q, def.name);
	if (frames.size() != expectedFrameCount(def))
		return false;
	const QList<VariableTarget> checked =
		def.kind == DerivedCaseKind::Steps ? QList<VariableTarget>{primaryTarget(ctx)} : wanted;
	QList<VariableTarget> missing;
	for (const VariableTarget& t : checked)
	{
		bool present = true;
		for (int f : frames)
		{
			if (!derivedBlockOf(corpus, f, t.var, t.compo, nullptr, nullptr))
			{
				present = false;
				break;
			}
		}
		if (!present)
			missing << t;
	}
	if (missing.isEmpty())
		return true;

	//探测帧：依赖自己的首个原生来源行
	int probeFrame = -1;
	for (const DerivedSourceRow& row : def.rows)
	{
		if (row.isDerived)
			continue;
		probeFrame = nativeFrameIdOf(row, q, *corpus);
		if (probeFrame > 0)
			break;
	}
	if (probeFrame <= 0)
		return false;	//没有原生来源可探测：按不新鲜处理
	SelectionSnapshot snapshot(corpus, ctx.postName);
	snapshot.take(probeFrame);
	for (const VariableTarget& t : missing)
	{
		if (isKnownUnreadable(corpus.get(), ctx.postName, t))
			continue;	//本会话已探测过：读不出来，不算缺块
		QHash<int, double> values;
		if (corpus->isDerivedFrame(probeFrame))
			derivedBlockOf(corpus, probeFrame, t.var, t.compo, &values, nullptr);
		else if (mPostDerivedCaseEngine::readTargetFrame(ctx, probeFrame, t, true))
			values = registeredFrameValues(q, probeFrame, nullptr);
		if (!values.isEmpty())
			return false;	//读得出来却缺块：不新鲜
		markUnreadable(corpus.get(), ctx.postName, t);
	}
	return true;
}

//来源帧元数据里按名取变量条目
const postbridge::FrameVariableMetadata* entryOf(const postbridge::FrameMetadata& md, const QString& var)
{
	for (const auto& v : md.variables)
		if (QString::fromStdString(v.name) == var)
			return &v;
	return nullptr;
}

/*
* 按目标取值：派生帧读 corpus 值块；文件帧按目标的层名/复部模式登记后从 q 读回
*（与显示链同径同值）。quiet=读数失败不落输出窗（全变量生成的探测与逐目标
* 读数用，跳过的目标由引擎汇总提示一次）。
*/
bool readTargetValues(const BridgeSession& bridge, const mPostDerivedCaseEngine::GenerateContext& ctx,
	int frameId, const VariableTarget& target, QHash<int, double>* values, int* varType,
	bool quiet = false)
{
	if (bridge.corpus->isDerivedFrame(frameId))
		return derivedBlockOf(bridge.corpus, frameId, target.var, target.compo, values, varType);
	if (!mPostDerivedCaseEngine::readTargetFrame(ctx, frameId, target, quiet))
		return false;
	*values = registeredFrameValues(*bridge.q, frameId, varType);
	return true;
}

//云图当前变量取值（步序列在用）
bool readSourceValues(const BridgeSession& bridge, const mPostDerivedCaseEngine::GenerateContext& ctx,
	int frameId, QHash<int, double>* values, int* varType)
{
	return readTargetValues(bridge, ctx, frameId, primaryTarget(ctx), values, varType);
}

//累加结果转值块：身份/层/复部/域照目标，值行 float 承载，元数据条目取参考帧同名条目
MaterializedBlock makeBlock(const VariableTarget& t, const QHash<int, double>& values,
	const postbridge::FrameMetadata* refMd)
{
	MaterializedBlock block;
	block.value.variable = t.var.trimmed().toStdString();
	block.value.component = t.compo.trimmed().toStdString();
	block.value.layer = t.layer.trimmed().toStdString();
	block.value.complexPart = t.complexMode.trimmed().toStdString();
	block.value.varType = t.varType;
	block.value.rows.reserve(static_cast<std::size_t>(values.size()));
	for (auto it = values.constBegin(); it != values.constEnd(); ++it)
		block.value.rows.emplace_back(it.key(), static_cast<float>(it.value()));
	block.entry = refMd != nullptr ? entryOf(*refMd, t.var) : nullptr;
	return block;
}

	/*
	* 生成调用路径上的定义 id。依赖预生成会嵌套调用生成器，同一次生成里各层
	* 共用这一份：路径上重复出现即成环，已有两个定义即超过两层（与
	* store::checkReferences 同口径）。只在 UI 线程的生成链里使用。
	*/
	QSet<int>& generationPath()
	{
		static QSet<int> path;
		return path;
	}

	//进入一次生成：构造时把定义 id 压进路径，析构时弹出
	class GenerationScope
	{
	public:
		explicit GenerationScope(int defId) : _defId(defId) { generationPath().insert(defId); }
		~GenerationScope() { generationPath().remove(_defId); }
		GenerationScope(const GenerationScope&) = delete;
		GenerationScope& operator=(const GenerationScope&) = delete;
	private:
		int _defId;
	};

/*
* 依赖预生成：被引用定义已按要的变量生成过就直接用；否则按它的类型生成。
* wanted=外层要的目标集：包络/线性叠加类型的依赖按它做全变量生成（外层顶层
* 生成时就是候选集，被引用工况由此含全部可读变量）；步序列类型的依赖只物化
* 云图当前变量（它的帧只有一块，外层的目标集随后收窄到这一块）。
* 成环、超两层在这里按生成调用路径兜底拦截（面板提交时 store::checkReferences
* 是第一道）。
*/
bool ensureDependency(int defId, const QList<DerivedCaseDefinition>& allDefs, const BridgeSession& bridge,
	const mPostDerivedCaseEngine::GenerateContext& ctx, const QList<VariableTarget>& wanted, QString* errMsg)
{
	const auto fail = [errMsg](const QString& message)
	{
		if (errMsg != nullptr)
			*errMsg = message;
		return false;
	};
	const DerivedCaseDefinition* target = defById(allDefs, defId);
	if (target == nullptr)
		return fail(QString::fromUtf8("所选派生工况不可用，请重新选择。"));
	if (target->kind == DerivedCaseKind::Scalar)
		return fail(QString::fromUtf8("标量运算不允许被引用。"));
	if (generationPath().contains(defId))
		return fail(QString::fromUtf8("不能引用自身或形成循环引用。"));
	if (generationPath().size() >= 2)
		return fail(QString::fromUtf8("最多支持两层派生工况引用。"));
	if (!target->configured || target->rows.isEmpty())
		return fail(QString::fromUtf8("派生工况“%1”待配置，请先配置有效来源。").arg(target->name));
	if (dependencyFresh(bridge.corpus, *bridge.q, *target, ctx, wanted))
		return true;

	mPostDerivedCaseEngine::GenerateContext inner = ctx;
	if (target->kind != DerivedCaseKind::Steps)
		inner.targets = wanted;
	QString innerError;
	bool ok = false;
	switch (target->kind)
	{
	case DerivedCaseKind::Steps:
		ok = mPostDerivedCaseEngine::generateSteps(*target, allDefs, ctx, &innerError);
		break;
	case DerivedCaseKind::Envelope:
		ok = mPostDerivedCaseEngine::generateEnvelope(*target, allDefs, inner, &innerError);
		break;
	case DerivedCaseKind::Superposition:
		ok = mPostDerivedCaseEngine::generateLinearSuperposition(*target, allDefs, inner, &innerError);
		break;
	default:
		break;
	}
	if (!ok)
		return fail(QString::fromUtf8("生成被引用的派生工况“%1”失败：%2").arg(target->name).arg(innerError));
	return true;
}

//原生来源行的帧号（不触发依赖预生成）：行上带帧号就用帧号，否则按工况加短帧名
//反查文件帧。解析不出=-1
int nativeFrameIdOf(const DerivedSourceRow& row, const postbridge::PostCorpusQuery& q,
	const postbridge::PostCorpus& corpus)
{
	int frameId = row.frameId;
	if (frameId <= 0)
		frameId = frameIdByCaseAndFrameName(q, row.name, row.frame);
	if (frameId <= 0 || !corpus.frameAlive(frameId))
		return -1;
	return frameId;
}

/*
* 按行序把定义的来源行解析成可读帧，全部行解析成功才返回 true——调用方据此
* 才清自己的旧帧，解析失败不动已生成的结果。
* 原生行：行上带帧号就用帧号（线性叠加面板直存），否则按工况加短帧名反查文件帧。
* 派生行：先做依赖预生成（按 wanted 目标集，见 ensureDependency），再按子行 id
* 定位到被引用定义的那一步（线性叠加/包络取唯一帧）。
*/
bool resolveSourceFrames(const DerivedCaseDefinition& def, const QList<DerivedCaseDefinition>& allDefs,
	const BridgeSession& bridge, const mPostDerivedCaseEngine::GenerateContext& ctx,
	QList<ResolvedSource>* out, QString* errMsg, const QList<VariableTarget>& wanted)
{
	const auto fail = [errMsg](const QString& message)
	{
		if (errMsg != nullptr)
			*errMsg = message;
		return false;
	};
	for (const DerivedSourceRow& row : def.rows)
	{
		ResolvedSource src;
		bool ok = false;
		src.scale = row.scale.trimmed().toDouble(&ok);
		if (!ok || !qIsFinite(src.scale))
			return fail(QString::fromUtf8("所选工况的缩放系数须为有限数值。"));

		if (!row.isDerived)
		{
			const int frameId = nativeFrameIdOf(row, *bridge.q, *bridge.corpus);
			if (frameId <= 0)
				return fail(QString::fromUtf8("来源不可用：%1 / %2。").arg(row.name).arg(row.frame));
			src.frameId = frameId;
		}
		else
		{
			QString refRowId;
			int targetId = row.derivedId;
			int parsedId = 0;
			if (mPostDerivedCaseStore::parseDerivedRowId(row.id, &parsedId, &refRowId) && targetId <= 0)
				targetId = parsedId;
			if (targetId <= 0)
				return fail(QString::fromUtf8("所选派生工况不可用，请重新选择。"));
			if (!ensureDependency(targetId, allDefs, bridge, ctx, wanted, errMsg))
				return false;

			const DerivedCaseDefinition* target = defById(allDefs, targetId);
			const QList<int> frames = aliveDerivedFrames(*bridge.q, target->name);
			int frameId = 0;
			if (target->kind == DerivedCaseKind::Steps)
			{
				//子行 id 在被引用定义的行里定位到第几步
				int index = -1;
				for (int i = 0; i < target->rows.size(); ++i)
				{
					if (target->rows.at(i).id == refRowId)
					{
						index = i;
						break;
					}
				}
				if (index >= 0 && index < frames.size())
					frameId = frames.at(index);
			}
			else if (!frames.isEmpty())
			{
				frameId = frames.first();
			}
			if (frameId <= 0)
				return fail(QString::fromUtf8("来源不可用：%1 / %2。").arg(row.name).arg(row.frame));
			src.frameId = frameId;
			src.isDerived = true;
		}
		out->append(src);
	}
	return true;
}

	//三个生成器共用的预检：名称/上下文/变量非空、桥会话有效、不与分析工况重名
	bool precheck(const DerivedCaseDefinition& def, const BridgeSession& bridge,
		const mPostDerivedCaseEngine::GenerateContext& ctx, QString* errMsg)
	{
		if (def.name.trimmed().isEmpty() || ctx.postName.trimmed().isEmpty())
		{
			if (errMsg != nullptr)
				*errMsg = QString::fromUtf8("生成上下文无效，请确认已打开后处理结果。");
			return false;
		}
		//SolidColor 为伪变量无结果数据，无可物化内容
		if (ctx.var.trimmed().isEmpty() || ctx.var == QStringLiteral("SolidColor"))
		{
			if (errMsg != nullptr)
				*errMsg = QString::fromUtf8("请先在云图中选择结果变量。");
			return false;
		}
		if (!bridge.valid())
		{
			if (errMsg != nullptr)
				*errMsg = QString::fromUtf8("生成上下文无效，请确认已打开后处理结果。");
			return false;
		}
		//派生工况以定义名为工况名物化，不得与分析工况重名
		if (nativeCaseNames(*bridge.q).contains(def.name))
		{
			if (errMsg != nullptr)
				*errMsg = QString::fromUtf8("派生工况名称与分析工况重名，请修改名称。");
			return false;
		}
		return true;
	}
}

//全变量物化的目标枚举与目标定案件（仅本编译单元可见）
namespace
{

//目标集里按身份找下标（变量+分量相等，去首尾空白比对），查无=-1
int indexOfTarget(const QList<VariableTarget>& targets, const QString& var, const QString& compo)
{
	for (int i = 0; i < targets.size(); ++i)
		if (targets.at(i).var.trimmed() == var.trimmed() && targets.at(i).compo.trimmed() == compo.trimmed())
			return i;
	return -1;
}

//提示文案里的目标名："变量 分量"（整变量只有变量名）
QString targetLabel(const VariableTarget& t)
{
	return t.compo.trimmed().isEmpty() ? t.var : t.var + QLatin1Char(' ') + t.compo;
}

/*
* 来源帧元数据的"变量→可选分量"表：GUI 分量下拉同口径（qCompoNamesOf，含追加
* 的伪分量 Mag/Pressure）；标量变量分量表为空时给一个空分量名，表示整变量
* 标量场。
*/
QList<QPair<QString, QStringList>> variableComposOf(const postbridge::FrameMetadata& md)
{
	QList<QPair<QString, QStringList>> table;
	for (const auto& v : md.variables)
	{
		QStringList comps = PostWindow::qCompoNamesOf(v);
		if (comps.isEmpty())
			comps << QString();
		table << qMakePair(QString::fromStdString(v.name), comps);
	}
	return table;
}

//数据级复数标记：逐分量复数表里有非零项（频响语料）。与显示链"按复数处理"的
// 判定（qCompoComplexEffective，含 isMag 特例）不同——那是读取时带不带复部模式的
// 依据，这里是"合量能不能由三个分量块算出"的依据
bool complexData(const postbridge::FrameVariableMetadata& entry)
{
	for (char c : entry.compoComplex)
		if (c != 0)
			return true;
	return false;
}

/*
* 按"变量→可选分量"表和参考帧元数据造目标：层名（云图当前层在该变量层表里
* 才用，否则首层）、复部模式（显示链同款判定：该分量按复数处理才沿用云图当前
* 模式）、域类型照元数据；伪分量=不在元数据分量表里的分量。
*/
QList<VariableTarget> makeTargets(const QList<QPair<QString, QStringList>>& table,
	const postbridge::FrameMetadata& refMd, const mPostDerivedCaseEngine::GenerateContext& ctx)
{
	QList<VariableTarget> out;
	for (const QPair<QString, QStringList>& vc : table)
	{
		const postbridge::FrameVariableMetadata* entry = entryOf(refMd, vc.first);
		if (entry == nullptr)
			continue;
		for (const QString& compo : vc.second)
		{
			VariableTarget t;
			t.var = vc.first;
			t.compo = compo;
			t.pseudo = !entry->compoNames.empty() && PostWindow::compoIndexOf(*entry, compo) < 0;
			t.layer = mPostDerivedCaseEngine::resolveLayerName(PostWindow::qLayerNamesOf(*entry), ctx.layer);
			t.complexMode = mPostDerivedCaseEngine::resolveComplexMode(
				PostWindow::qCompoComplexEffective(*entry, compo), ctx.complexMode);
			t.varType = entry->varType;
			out.append(t);
		}
	}
	return out;
}

/*
* 候选目标集：原生来源帧元数据"变量→可选分量"表的交集，顺序照首个原生来源
* 帧；上层传了 targets（嵌套生成）时再与之求交——被引用工况只按外层要的变量
* 生成。没有原生来源行（全是派生引用）时原样沿用上层的目标集（可能为空），
* 由 narrowToDerivedSources 按派生来源的实有块补齐。原生行解析不出帧号=失败
*（与 resolveSourceFrames 同判，这里提前到依赖预生成之前）。
*/
bool candidateTargets(const DerivedCaseDefinition& def, const BridgeSession& bridge,
	const mPostDerivedCaseEngine::GenerateContext& ctx, QList<VariableTarget>* out, QString* errMsg)
{
	QList<QList<QPair<QString, QStringList>>> tables;
	const postbridge::FrameMetadata* refMd = nullptr;
	for (const DerivedSourceRow& row : def.rows)
	{
		if (row.isDerived)
			continue;
		const int frameId = nativeFrameIdOf(row, *bridge.q, *bridge.corpus);
		if (frameId <= 0)
		{
			if (errMsg != nullptr)
				*errMsg = QString::fromUtf8("来源不可用：%1 / %2。").arg(row.name).arg(row.frame);
			return false;
		}
		const postbridge::FrameMetadata* md = bridge.corpus->metadataFor(frameId);
		if (md == nullptr)
			continue;
		const QList<QPair<QString, QStringList>> table = variableComposOf(*md);
		if (table.isEmpty())
			continue;
		tables << table;
		if (refMd == nullptr)
			refMd = md;
	}
	if (tables.isEmpty())
	{
		*out = ctx.targets;
		return true;
	}
	QList<VariableTarget> targets =
		makeTargets(mPostDerivedCaseEngine::intersectVariableCompos(tables), *refMd, ctx);
	if (!ctx.targets.isEmpty())
	{
		//嵌套生成：只留上层也要的
		QList<VariableTarget> kept;
		for (const VariableTarget& t : targets)
			for (const VariableTarget& wanted : ctx.targets)
				if (sameTarget(t, wanted))
				{
					kept << t;
					break;
				}
		targets = kept;
	}
	*out = targets;
	return true;
}

/*
* 派生来源实有块求交：被引用工况的帧上没有的目标剔除，记进 skipped。包络/线性
* 叠加类型的依赖刚按候选集重新生成过，通常全有；步序列帧只有它的生成变量一块，
* 目标集随之收窄到它。候选集为空（没有原生来源行）时以首个派生来源帧的实有
* 块起步。
*/
void narrowToDerivedSources(const QList<ResolvedSource>& sources, const BridgeSession& bridge,
	QList<VariableTarget>* targets, QStringList* skipped)
{
	if (targets->isEmpty())
	{
		for (const ResolvedSource& src : sources)
		{
			if (!src.isDerived)
				continue;
			const std::vector<postbridge::PostCorpus::DerivedFrameValues>* blocks =
				bridge.corpus->derivedBlocksOf(src.frameId);
			if (blocks == nullptr)
				continue;
			for (const auto& b : *blocks)
			{
				VariableTarget t;
				t.var = QString::fromStdString(b.variable);
				t.compo = QString::fromStdString(b.component);
				t.varType = b.varType;
				targets->append(t);
			}
			break;
		}
	}
	for (const ResolvedSource& src : sources)
	{
		if (!src.isDerived)
			continue;
		QList<VariableTarget> kept;
		for (const VariableTarget& t : *targets)
		{
			if (bridge.corpus->derivedValuesFor(src.frameId, t.var.trimmed().toStdString(),
					t.compo.trimmed().toStdString()) != nullptr)
				kept << t;
			else if (!skipped->contains(targetLabel(t)))
				skipped->append(targetLabel(t));
		}
		*targets = kept;
	}
}

/*
* 目标定案结果。targets=要物化的目标（非伪分量在前、伪分量在后）；
* magnitudeSources 与 targets 平行：合量目标记它的三个分量目标下标，其余为空；
* keyCounts 与 targets 平行：探测帧上的键数（内存预估用）。
*/
struct TargetPlan
{
	QList<VariableTarget> targets;
	QList<QList<int>> magnitudeSources;
	QList<int> keyCounts;
};

/*
* 在探测帧上读一个目标。读得出来返回键数；读不出来时非云图当前变量的目标跳过
*（*keys=-1，记进 skipped），云图当前变量读不出来整体失败。读不出来的目标
* 记进会话缓存，后续不再重试（见 unreadableTargets）。
*/
bool probeTarget(const BridgeSession& bridge, const mPostDerivedCaseEngine::GenerateContext& ctx,
	int frameId, const VariableTarget& t, const VariableTarget& primary, int* keys,
	QStringList* skipped, QString* errMsg)
{
	if (isKnownUnreadable(bridge.corpus.get(), ctx.postName, t) && !sameTarget(t, primary))
	{
		skipped->append(targetLabel(t));
		*keys = -1;
		return true;
	}
	QHash<int, double> values;
	const bool readOk = readTargetValues(bridge, ctx, frameId, t, &values, nullptr, true);
	if (readOk && !values.isEmpty())
	{
		*keys = static_cast<int>(values.size());
		return true;
	}
	markUnreadable(bridge.corpus.get(), ctx.postName, t);
	if (sameTarget(t, primary))
	{
		if (errMsg != nullptr)
			*errMsg = readOk ? QString::fromUtf8("来源帧无结果数据：帧%1。").arg(frameId)
							 : QString::fromUtf8("读取结果分量失败：帧%1。").arg(frameId);
		return false;
	}
	skipped->append(targetLabel(t));
	*keys = -1;
	return true;
}

/*
* 目标定案（探测帧=首个来源帧）：
*  - 非伪分量逐个探测，读不出来的剔除——元数据里有显示链读不了的特殊变量
*   （刚性墙位置之类），逐帧报错既吵又拖慢生成，这里只在首帧读一次、汇总提示；
*  - 伪分量：deriveMag 且变量基础分量恰好 3 个、非复数结果、三个分量目标都在场
*   时定为合量目标（不读源，由叠加后的三个分量块取模）；其余情形当普通标量
*   探测。
*/
bool planTargets(const BridgeSession& bridge, const ResolvedSource& first, SelectionSnapshot* snapshot,
	const mPostDerivedCaseEngine::GenerateContext& ctx, bool deriveMag,
	const QList<VariableTarget>& candidates, TargetPlan* plan, QStringList* skipped,
	const std::function<bool()>& tick, QString* errMsg)
{
	snapshot->take(first.frameId);	//探测同样逐目标读源帧，先记下这一帧的登记
	const VariableTarget primary = primaryTarget(ctx);
	plan->targets.clear();
	plan->magnitudeSources.clear();
	plan->keyCounts.clear();
	for (const VariableTarget& t : candidates)
	{
		if (t.pseudo)
			continue;
		if (!tick())
		{
			if (errMsg != nullptr)
				*errMsg = QString::fromUtf8("已取消生成。");
			return false;
		}
		int keys = 0;
		if (!probeTarget(bridge, ctx, first.frameId, t, primary, &keys, skipped, errMsg))
			return false;
		if (keys < 0)
			continue;
		plan->targets << t;
		plan->magnitudeSources << QList<int>();
		plan->keyCounts << keys;
	}
	const postbridge::FrameMetadata* md = bridge.corpus->metadataFor(first.frameId);
	for (const VariableTarget& t : candidates)
	{
		if (!t.pseudo)
			continue;
		QList<int> comps;
		if (deriveMag && md != nullptr)
		{
			const postbridge::FrameVariableMetadata* entry = entryOf(*md, t.var);
			if (entry != nullptr && entry->compoNames.size() == 3 && !complexData(*entry))
				for (const auto& name : entry->compoNames)
				{
					const int idx = indexOfTarget(plan->targets, t.var, QString::fromStdString(name));
					if (idx < 0)
					{
						comps.clear();
						break;
					}
					comps << idx;
				}
		}
		if (comps.size() == 3)
		{
			plan->targets << t;
			plan->magnitudeSources << comps;
			plan->keyCounts << plan->keyCounts.at(comps.first());
			continue;
		}
		if (!tick())
		{
			if (errMsg != nullptr)
				*errMsg = QString::fromUtf8("已取消生成。");
			return false;
		}
		int keys = 0;
		if (!probeTarget(bridge, ctx, first.frameId, t, primary, &keys, skipped, errMsg))
			return false;
		if (keys < 0)
			continue;
		plan->targets << t;
		plan->magnitudeSources << QList<int>();
		plan->keyCounts << keys;
	}
	return true;
}

//一批累加器驻留内存的上限。每个键的累加器开销按 QHash 节点估：叠加一张表
// 64B、包络四张表 192B（Debug 堆更胖，按此留余量）
const qint64 kAccumulatorBudgetBytes = 384ll * 1024 * 1024;

/*
* 目标分批：累加器按批驻留，一批算完就转成值块释放，峰值内存有上界。合量目标
* 与它的三个分量目标必须同批。读数总次数不随分批增加（每个"帧×目标"只读一次）。
*/
QList<QList<int>> formBatches(const TargetPlan& plan, bool envelope)
{
	const qint64 perKey = envelope ? 192 : 64;
	QHash<int, int> magnitudeOf;	//分量目标下标→依赖它的合量目标下标
	for (int mi = 0; mi < plan.targets.size(); ++mi)
		for (int ci : plan.magnitudeSources.at(mi))
			magnitudeOf.insert(ci, mi);

	QSet<int> done;
	QList<QList<int>> batches;
	QList<int> current;
	qint64 currentBytes = 0;
	const auto flush = [&batches, &current, &currentBytes]()
	{
		if (!current.isEmpty())
		{
			batches << current;
			current.clear();
			currentBytes = 0;
		}
	};
	for (int ti = 0; ti < plan.targets.size(); ++ti)
	{
		if (done.contains(ti))
			continue;
		QList<int> unit;
		qint64 bytes = 0;
		const auto add = [&done, &unit, &bytes, &plan, perKey](int idx)
		{
			if (done.contains(idx))
				return;
			done.insert(idx);
			unit << idx;
			bytes += static_cast<qint64>(plan.keyCounts.at(idx)) * perKey;
		};
		add(ti);
		if (magnitudeOf.contains(ti))
		{
			//合量目标跟着它的分量目标同批
			const int mi = magnitudeOf.value(ti);
			if (!done.contains(mi))
			{
				for (int ci : plan.magnitudeSources.at(mi))
					add(ci);
				add(mi);
			}
		}
		if (!current.isEmpty() && currentBytes + bytes > kAccumulatorBudgetBytes)
			flush();
		current << unit;
		currentBytes += bytes;
	}
	flush();
	return batches;
}

//被跳过的目标汇总提示一次（探测读不出来的、派生来源没有的、中途失数据的）
void reportSkipped(const QString& caseName, const QStringList& skipped)
{
	if (skipped.isEmpty())
		return;
	mGlobalSignals::getInstance()->outputMessageSig(2,
		QString::fromUtf8("派生工况“%1”生成：以下结果读取不了或来源不含，已跳过：%2")
			.arg(caseName, skipped.join(QStringLiteral("、"))), true);
}

/*
* 全变量生成的公共前段：候选目标（原生来源帧"变量×分量"的交集）→ 来源解析
* （派生来源按候选集做依赖预生成）→ 派生来源实有块求交 → 首帧探测定案 → 内存
* 预检。全部通过才返回 true；任何一步失败都不动已生成的结果。云图当前变量必须
* 在定案目标里——生成后云图切到这个工况显示的就是它。
*/
bool prepareAllVariables(const DerivedCaseDefinition& def, const QList<DerivedCaseDefinition>& allDefs,
	const BridgeSession& bridge, SelectionSnapshot* snapshot, const mPostDerivedCaseEngine::GenerateContext& ctx,
	bool deriveMag, QList<ResolvedSource>* sources, TargetPlan* plan, QStringList* skipped, QString* errMsg)
{
	const auto fail = [errMsg](const QString& message)
	{
		if (errMsg != nullptr)
			*errMsg = message;
		return false;
	};
	QList<VariableTarget> candidates;
	if (!candidateTargets(def, bridge, ctx, &candidates, errMsg))
		return false;
	if (!resolveSourceFrames(def, allDefs, bridge, ctx, sources, errMsg, candidates))
		return false;
	narrowToDerivedSources(*sources, bridge, &candidates, skipped);
	const VariableTarget primary = primaryTarget(ctx);
	if (indexOfTarget(candidates, primary.var, primary.compo) < 0)
		return fail(QString::fromUtf8("来源工况不含云图当前变量 %1，无法生成。").arg(targetLabel(primary)));
	//目标探测可能很慢：读不出来的目标（多为值层不支持按需读值的单元变量）每试一次
	//都要把它的整段数据走一遍，大文件上一次几秒到几十秒。探测期间给进度框，可取消
	QProgressDialog probe(QString::fromUtf8("正在读取派生工况的来源结果：%1").arg(def.name),
		QString::fromUtf8("取消"), 0, candidates.size(), ctx.progressParent);
	probe.setWindowTitle(QString::fromUtf8("派生工况生成"));
	probe.setWindowModality(Qt::WindowModal);
	probe.setMinimumDuration(300);
	int probed = 0;
	const auto tick = [&probe, &probed]() -> bool
	{
		probe.setValue(probed++);
		QCoreApplication::processEvents();
		return !probe.wasCanceled();
	};
	if (!planTargets(bridge, sources->first(), snapshot, ctx, deriveMag, candidates, plan, skipped, tick, errMsg))
		return false;
	if (plan->targets.isEmpty())
		return fail(QString::fromUtf8("没有可读取的结果变量。"));
	//内存预估=全部值块常驻量（值行 float 承载，8B/键）
	qint64 estimated = 0;
	for (int keys : plan->keyCounts)
		estimated += static_cast<qint64>(keys) * static_cast<qint64>(sizeof(std::pair<int, float>));
	if (ctx.memoryConfirm != nullptr && !ctx.memoryConfirm(estimated, plan->targets.size()))
		return fail(QString::fromUtf8("已取消生成。"));
	return true;
}

} // namespace

namespace PostWindow
{
bool mPostDerivedCaseEngine::readTargetFrame(const GenerateContext& ctx, int frameId,
	const VariableTarget& target, bool quiet)
{
	// X1 件2：新格式为唯一供源（getDataFlag 恒真，守卫拆；旧格式 mMxdbThread
	// 分支随 db 库族退役删除）
	mIMxdbFile1* mxdbReader = new mIMxdbFile1;
	bool readOk = false;
	if (target.var == QStringLiteral("ElementNodalForce"))
		readOk = mxdbReader->readCloudData(ctx.postName, frameId, target.var, target.compo);
	else
		readOk = mxdbReader->readCloudData(ctx.postName, frameId, target.var, target.compo,
			target.layer, target.complexMode, QStringLiteral("Global"), QVector<double>{});
	delete mxdbReader;
	if (!readOk && !quiet)
		reportDerivedReadFailure(frameId, target.var, target.compo, ctx.postPathName);
	return readOk;
}

bool mPostDerivedCaseEngine::readSourceFrame(const GenerateContext& ctx, int frameId, bool quiet)
{
	return readTargetFrame(ctx, frameId, primaryTarget(ctx), quiet);
}

QList<QPair<QString, QStringList>> mPostDerivedCaseEngine::intersectVariableCompos(
	const QList<QList<QPair<QString, QStringList>>>& sources)
{
	QList<QPair<QString, QStringList>> out;
	if (sources.isEmpty())
		return out;
	out = sources.first();
	for (int s = 1; s < sources.size() && !out.isEmpty(); ++s)
	{
		const QList<QPair<QString, QStringList>>& other = sources.at(s);
		QList<QPair<QString, QStringList>> kept;
		for (const QPair<QString, QStringList>& vc : out)
		{
			const QPair<QString, QStringList>* found = nullptr;
			for (const QPair<QString, QStringList>& oc : other)
			{
				if (oc.first == vc.first)
				{
					found = &oc;
					break;
				}
			}
			QStringList comps;
			if (found != nullptr)
			{
				for (const QString& compo : vc.second)
					if (found->second.contains(compo))
						comps << compo;
			}
			if (!comps.isEmpty())
				kept << qMakePair(vc.first, comps);
		}
		out = kept;
	}
	return out;
}

QString mPostDerivedCaseEngine::resolveLayerName(const QStringList& variableLayers, const QString& cloudLayer)
{
	if (variableLayers.isEmpty())
		return QString();
	if (variableLayers.contains(cloudLayer))
		return cloudLayer;
	return variableLayers.first();
}

QString mPostDerivedCaseEngine::resolveComplexMode(bool complexVariable, const QString& cloudComplex)
{
	return complexVariable ? cloudComplex : QString();
}

bool mPostDerivedCaseEngine::deriveMagnitude(const QList<QHash<int, double>>& components,
	QHash<int, double>* out)
{
	if (components.size() != 3 || out == nullptr)
		return false;
	//以最小的表为基准遍历，另两张表按键查：三表都有的键才输出
	int base = 0;
	for (int i = 1; i < 3; ++i)
		if (components.at(i).size() < components.at(base).size())
			base = i;
	QHash<int, double> mag;
	for (auto it = components.at(base).constBegin(); it != components.at(base).constEnd(); ++it)
	{
		bool complete = true;
		double sum = 0.0;
		for (int i = 0; i < 3 && complete; ++i)
		{
			const auto found = components.at(i).constFind(it.key());
			if (found == components.at(i).constEnd())
				complete = false;
			else
				sum += found.value() * found.value();
		}
		if (complete)
			mag.insert(it.key(), std::sqrt(sum));
	}
	*out = mag;
	return true;
}

	bool mPostDerivedCaseEngine::generateSteps(const DerivedCaseDefinition& def,
		const QList<DerivedCaseDefinition>& allDefs, const GenerateContext& ctx,
		QString* errMsg)
	{
		const auto fail = [errMsg](const QString& message)
		{
			if (errMsg != nullptr)
				*errMsg = message;
			return false;
		};
		//失败/取消统一回滚本次登记的派生帧（corpus 唯一落点；旧帧在入口已清，
		//回滚只影响本次；corpus 没登记该工况时 removeDerivedCase 零命中不报错）
		const auto rollback = [&ctx, &def]()
		{
			const BridgeSession bridge = bridgeSessionOf(ctx.postName);
			if (bridge.valid())
				bridge.corpus->removeDerivedCase(def.name.toStdString());
		};

		const BridgeSession bridge = bridgeSessionOf(ctx.postName);
		if (!precheck(def, bridge, ctx, errMsg))
			return false;
		GenerationScope scope(def.id);

		//来源解析在前：依赖预生成随解析完成，解析失败时不清自己的旧帧
		if (def.rows.isEmpty())
			return fail(QString::fromUtf8("该派生工况待配置，请先配置有效来源。"));
		QList<ResolvedSource> sources;
		//步序列只物化云图当前变量：派生来源的依赖预生成也只按这一个目标
		const QList<VariableTarget> stepWanted = QList<VariableTarget>{primaryTarget(ctx)};
		if (!resolveSourceFrames(def, allDefs, bridge, ctx, &sources, errMsg, stepWanted))
			return false;

		//再生成语义：先清同名旧派生帧（墓碑、帧号不复用）
		bridge.corpus->removeDerivedCase(def.name.toStdString());

		QProgressDialog progress(QString::fromUtf8("正在生成派生工况：%1").arg(def.name),
			QString::fromUtf8("取消"), 0, sources.size(), ctx.progressParent);
		progress.setWindowTitle(QString::fromUtf8("步序列生成"));
		progress.setWindowModality(Qt::WindowModal);
		progress.setMinimumDuration(300);	//短任务不闪框（一键生成动画先例）

		for (int i = 0; i < sources.size(); ++i)
		{
			progress.setValue(i);
			QCoreApplication::processEvents();
			if (progress.wasCanceled())
			{
				rollback();
				return fail(QString::fromUtf8("已取消生成。"));
			}

			const ResolvedSource& src = sources.at(i);
			const int frameId = src.frameId;

			//取值（文件帧经 readCloudData 登记后读回；派生帧读值块）
			int varType = -1;
			QHash<int, double> source;
			if (!readSourceValues(bridge, ctx, frameId, &source, &varType))
			{
				rollback();
				return fail(QString::fromUtf8("读取结果分量失败：帧%1。").arg(frameId));
			}
			if (source.isEmpty())
			{
				rollback();
				return fail(QString::fromUtf8("来源帧无结果数据：帧%1。").arg(frameId));
			}

			QHash<int, double> scaled;
			if (src.scale == 1.0)
				scaled = source;
			else
			{
				for (auto it = source.constBegin(); it != source.constEnd(); ++it)
					scaled[it.key()] = it.value() * src.scale;
			}

			// 源帧位移×缩放（步序列变形随帧，2026-11-20 动画变形修复）：源帧可为
			// 文件帧（corpus 惰性装载）或派生帧（链式步序列读其登记位移，缩放自然
			// 复合）；无位移源帧→不登记（派生帧零位移如实）
			const std::vector<MxPostStruct::Vec3>* srcDisp = bridge.corpus->displacementFor(frameId);
			std::vector<MxPostStruct::Vec3> scaledDisp;
			const std::vector<MxPostStruct::Vec3>* stepDisp = nullptr;
			if (srcDisp != nullptr && !srcDisp->empty())
			{
				if (src.scale == 1.0)
					stepDisp = srcDisp;
				else
				{
					scaledDisp.reserve(srcDisp->size());
					for (const MxPostStruct::Vec3& d : *srcDisp)
						scaledDisp.push_back(MxPostStruct::Vec3{
							d.x * src.scale, d.y * src.scale, d.z * src.scale });
					stepDisp = &scaledDisp;
				}
			}

			//值域夹 0：未装载 -1 按节点域处理（corpus 值域只有 0 节点/1 单元）
			const int appended = appendDerivedValues(bridge.corpus, def.name, frameId,
				frameTimeOf(*bridge.q, frameId), ctx.var, ctx.compo, qMax(varType, 0), scaled,
				stepDisp);
			if (appended < 0)
			{
				rollback();
				return fail(QString::fromUtf8("物化派生帧失败：帧%1。").arg(frameId));
			}
		}
		progress.setValue(sources.size());
		return true;
	}

	bool mPostDerivedCaseEngine::envelopeFeed(EnvelopeAccumulator& acc,
		const QHash<int, double>& frameValues)
	{
		if (frameValues.isEmpty())
			return false;	//空帧：交集必空
		if (acc.fedFrames == 0)
		{
			for (auto it = frameValues.constBegin(); it != frameValues.constEnd(); ++it)
			{
				acc.minByKey[it.key()] = it.value();
				acc.maxByKey[it.key()] = it.value();
				acc.minSourceByKey[it.key()] = 0;
				acc.maxSourceByKey[it.key()] = 0;
			}
			acc.fedFrames = 1;
			return true;
		}
		//键域交集收缩：运行域中不在本帧的键剔除（keys() 取拷贝，移除安全）
		const QList<int> runningKeys = acc.minByKey.keys();
		for (int key : runningKeys)
		{
			if (!frameValues.contains(key))
			{
				acc.minByKey.remove(key);
				acc.maxByKey.remove(key);
				acc.minSourceByKey.remove(key);
				acc.maxSourceByKey.remove(key);
				acc.keysIntersected = true;
			}
		}
		//域内键更新运行极值（本帧独有键不在交集域，跳过）
		const int sourceIndex = acc.fedFrames;
		for (auto it = frameValues.constBegin(); it != frameValues.constEnd(); ++it)
		{
			const int key = it.key();
			if (!acc.minByKey.contains(key))
				continue;
			if (it.value() < acc.minByKey[key])
			{
				acc.minByKey[key] = it.value();
				acc.minSourceByKey[key] = sourceIndex;
			}
			if (it.value() > acc.maxByKey[key])
			{
				acc.maxByKey[key] = it.value();
				acc.maxSourceByKey[key] = sourceIndex;
			}
		}
		++acc.fedFrames;
		return !acc.minByKey.isEmpty();
	}

	QHash<int, double> mPostDerivedCaseEngine::envelopeReduce(
		const EnvelopeAccumulator& acc, int envelopeType)
	{
		QHash<int, double> out;
		switch (envelopeType)
		{
		case 0:	//Min
			out = acc.minByKey;
			break;
		case 2:	//Extreme：绝对值最大者取原值（|max|==|min| 并列取 max 侧）
			for (auto it = acc.minByKey.constBegin(); it != acc.minByKey.constEnd(); ++it)
			{
				const double vmin = it.value();
				const double vmax = acc.maxByKey.value(it.key());
				out[it.key()] = (qAbs(vmax) >= qAbs(vmin)) ? vmax : vmin;
			}
			break;
		case 3:	//Range：极差
			for (auto it = acc.minByKey.constBegin(); it != acc.minByKey.constEnd(); ++it)
				out[it.key()] = acc.maxByKey.value(it.key()) - it.value();
			break;
		case 1:	//Max（默认）
		default:
			out = acc.maxByKey;
			break;
		}
		return out;
	}

bool mPostDerivedCaseEngine::generateEnvelope(const DerivedCaseDefinition& def,
	const QList<DerivedCaseDefinition>& allDefs, const GenerateContext& ctx,
	QString* errMsg, GenerateReport* report)
{
	const auto fail = [errMsg](const QString& message)
	{
		if (errMsg != nullptr)
			*errMsg = message;
		return false;
	};
	//失败/取消统一回滚本次登记的派生帧（corpus 唯一落点；旧帧在入口已清，
	//回滚只影响本次；corpus 没登记该工况时 removeDerivedCase 零命中不报错）
	const auto rollback = [&ctx, &def]()
	{
		const BridgeSession bridge = bridgeSessionOf(ctx.postName);
		if (bridge.valid())
			bridge.corpus->removeDerivedCase(def.name.toStdString());
	};

	const BridgeSession bridge = bridgeSessionOf(ctx.postName);
	if (!precheck(def, bridge, ctx, errMsg))
		return false;
	GenerationScope scope(def.id);

	//来源解析与目标定案在前：依赖预生成随解析完成，这两段失败时不清自己的旧帧
	if (def.rows.isEmpty())
		return fail(QString::fromUtf8("该派生工况待配置，请先配置有效来源。"));
	//读数后恢复源帧的值选择登记：从目标探测起就要记（探测同样逐目标读源帧）
	SelectionSnapshot snapshot(bridge.corpus, ctx.postName);
	QList<ResolvedSource> sources;
	TargetPlan plan;
	QStringList skipped;
	if (!prepareAllVariables(def, allDefs, bridge, &snapshot, ctx, false, &sources, &plan, &skipped, errMsg))
		return false;
	const int primaryIndex = indexOfTarget(plan.targets, ctx.var, ctx.compo);
	const postbridge::FrameMetadata* refMd = bridge.corpus->metadataFor(sources.first().frameId);

	//再生成语义：先清同名旧派生帧（墓碑、帧号不复用）
	bridge.corpus->removeDerivedCase(def.name.toStdString());

	//伪分量在包络里是普通的标量场（读各源的值归约，逐节点取各源模的极大极小），
	//没有合量目标
	const QList<QList<int>> batches = formBatches(plan, true);
	QList<MaterializedBlock> blocks;
	QSet<int> dropped;	//中途读不出数据的目标（云图当前变量不在内——它读不出来整体失败）
	QStringList shrunk;
	int geometrySourceFrame = -1;	//云图当前变量首个成功喂入的源帧（几何治理模型共享源）
	double sourceTime = 0.0;
	const std::vector<MxPostStruct::Vec3>* geometryDisp = nullptr;	//几何源帧位移（包络帧显示形态取该帧）
	{
		QProgressDialog progress(QString::fromUtf8("正在生成派生工况：%1").arg(def.name),
			QString::fromUtf8("取消"), 0, sources.size() * plan.targets.size(), ctx.progressParent);
		progress.setWindowTitle(QString::fromUtf8("包络生成"));
		progress.setWindowModality(Qt::WindowModal);
		progress.setMinimumDuration(300);

		int step = 0;
		for (const QList<int>& batch : batches)
		{
			QHash<int, EnvelopeAccumulator> acc;
			for (int i = 0; i < sources.size(); ++i)
			{
				progress.setValue(step);
				QCoreApplication::processEvents();
				if (progress.wasCanceled())
				{
					rollback();
					return fail(QString::fromUtf8("已取消生成。"));
				}

				const ResolvedSource& src = sources.at(i);
				const int frameId = src.frameId;
				snapshot.take(frameId);
				for (int ti : batch)
				{
					if (dropped.contains(ti))
						continue;
					const VariableTarget& t = plan.targets.at(ti);
					QHash<int, double> source;
					const bool readOk = readTargetValues(bridge, ctx, frameId, t, &source, nullptr, true);
					if (!readOk || source.isEmpty())
					{
						if (ti == primaryIndex)
						{
							rollback();
							return fail(readOk ? QString::fromUtf8("来源帧无结果数据：帧%1。").arg(frameId)
												: QString::fromUtf8("读取结果分量失败：帧%1。").arg(frameId));
						}
						dropped.insert(ti);
						skipped << targetLabel(t);
						continue;
					}
					QHash<int, double> scaled;
					if (src.scale == 1.0)
						scaled = source;
					else
					{
						for (auto it = source.constBegin(); it != source.constEnd(); ++it)
							scaled[it.key()] = it.value() * src.scale;
					}
					if (!envelopeFeed(acc[ti], scaled))
					{
						if (ti == primaryIndex)
						{
							rollback();
							return fail(QString::fromUtf8("来源帧键域无交集，无法归约包络。"));
						}
						dropped.insert(ti);
						skipped << targetLabel(t);
						continue;
					}
					++step;
					if (ti == primaryIndex && geometrySourceFrame < 0)
					{
						geometrySourceFrame = frameId;
						sourceTime = frameTimeOf(*bridge.q, frameId);
						geometryDisp = bridge.corpus->displacementFor(frameId);
					}
				}
			}
			//本批归约转块，累加器随之释放
			for (int ti : batch)
			{
				if (dropped.contains(ti))
					continue;
				if (acc[ti].keysIntersected)
					shrunk << targetLabel(plan.targets.at(ti));
				blocks << makeBlock(plan.targets.at(ti), envelopeReduce(acc[ti], def.envelopeType), refMd);
			}
		}
		progress.setValue(sources.size() * plan.targets.size());
	}

	//键域收缩非致命：输出窗提示（按交集归约，用户可感知）
	if (!shrunk.isEmpty())
		mGlobalSignals::getInstance()->outputMessageSig(2,
			QString::fromUtf8("包络生成：以下结果的来源帧键域不一致，已按交集归约：%1")
				.arg(shrunk.join(QStringLiteral("、"))), true);
	reportSkipped(def.name, skipped);
	if (report != nullptr)
	{
		report->targetCount = blocks.size();
		report->skipped = skipped;
	}
	if (appendDerivedBlocks(bridge.corpus, def.name, geometrySourceFrame, sourceTime, blocks,
		ctx.var, ctx.compo, geometryDisp) < 0)
	{
		rollback();
		return fail(QString::fromUtf8("物化派生帧失败。"));
	}
	return true;
}

bool mPostDerivedCaseEngine::generateLinearSuperposition(const DerivedCaseDefinition& def,
	const QList<DerivedCaseDefinition>& allDefs, const GenerateContext& ctx,
	QString* errMsg, GenerateReport* report)
{
	const auto fail = [errMsg](const QString& message)
	{
		if (errMsg != nullptr)
			*errMsg = message;
		return false;
	};
	const auto rollback = [&ctx, &def]()
	{
		const BridgeSession bridge = bridgeSessionOf(ctx.postName);
		if (bridge.valid())
			bridge.corpus->removeDerivedCase(def.name.toStdString());
	};

	const BridgeSession bridge = bridgeSessionOf(ctx.postName);
	if (!precheck(def, bridge, ctx, errMsg))
		return false;
	GenerationScope scope(def.id);

	//来源解析与目标定案在前：依赖预生成随解析完成，这两段失败时不清自己的旧帧
	if (def.rows.isEmpty())
		return fail(QString::fromUtf8("生成上下文无效，请确认已打开后处理结果并勾选来源。"));
	//读数后恢复源帧的值选择登记：从目标探测起就要记（探测同样逐目标读源帧）
	SelectionSnapshot snapshot(bridge.corpus, ctx.postName);
	QList<ResolvedSource> sources;
	TargetPlan plan;
	QStringList skipped;
	if (!prepareAllVariables(def, allDefs, bridge, &snapshot, ctx, true, &sources, &plan, &skipped, errMsg))
		return false;
	const int primaryIndex = indexOfTarget(plan.targets, ctx.var, ctx.compo);
	const postbridge::FrameMetadata* refMd = bridge.corpus->metadataFor(sources.first().frameId);

	//同帧系数相加（QMap 键升序=帧号序）；系数钳制在 ±10000
	QMap<int, double> frameRatios;
	for (const ResolvedSource& src : sources)
		frameRatios[src.frameId] += src.scale;
	for (auto it = frameRatios.begin(); it != frameRatios.end(); ++it)
		it.value() = qBound(-10000.0, it.value(), 10000.0);

	//再生成语义：先清同名旧派生帧（墓碑、帧号不复用）
	bridge.corpus->removeDerivedCase(def.name.toStdString());

	const QList<QList<int>> batches = formBatches(plan, false);
	int readCount = 0;	//读源的目标数（合量目标不读源）
	for (const QList<int>& comps : plan.magnitudeSources)
		if (comps.size() != 3)
			++readCount;
	QList<MaterializedBlock> blocks;
	QSet<int> dropped;	//中途读不出数据的目标（云图当前变量不在内——它读不出来整体失败）
	std::vector<MxPostStruct::Vec3> summedDisp;	//Σ 系数×源帧位移（线性叠加变形=位移场同比例叠加，随物化登记）
	bool hasDisp = false;
	int geometrySourceFrame = -1;	//首帧（几何治理模型共享源）
	double sourceTime = 0.0;
	{
		QProgressDialog progress(QString::fromUtf8("正在生成派生工况：%1").arg(def.name),
			QString::fromUtf8("取消"), 0, frameRatios.size() * readCount, ctx.progressParent);
		progress.setWindowTitle(QString::fromUtf8("线性叠加生成"));
		progress.setWindowModality(Qt::WindowModal);
		progress.setMinimumDuration(300);

		int step = 0;
		for (int bi = 0; bi < batches.size(); ++bi)
		{
			const QList<int>& batch = batches.at(bi);
			QHash<int, QHash<int, double>> sums;	//目标下标→Σ 系数×值
			for (auto it = frameRatios.constBegin(); it != frameRatios.constEnd(); ++it)
			{
				progress.setValue(step);
				QCoreApplication::processEvents();
				if (progress.wasCanceled())
				{
					rollback();
					return fail(QString::fromUtf8("已取消生成。"));
				}

				const int frameId = it.key();
				const double ratio = it.value();
				snapshot.take(frameId);
				for (int ti : batch)
				{
					if (plan.magnitudeSources.at(ti).size() == 3 || dropped.contains(ti))
						continue;	//合量目标不读源
					QHash<int, double> source;
					const bool readOk = readTargetValues(bridge, ctx, frameId, plan.targets.at(ti), &source, nullptr, true);
					if (!readOk || source.isEmpty())
					{
						if (ti == primaryIndex)
						{
							rollback();
							return fail(readOk ? QString::fromUtf8("来源帧无结果数据：帧%1。").arg(frameId)
												: QString::fromUtf8("读取结果分量失败：帧%1。").arg(frameId));
						}
						dropped.insert(ti);
						skipped << targetLabel(plan.targets.at(ti));
						continue;
					}
					QHash<int, double>& acc = sums[ti];
					for (auto vit = source.constBegin(); vit != source.constEnd(); ++vit)
						acc[vit.key()] += vit.value() * ratio;
					++step;
				}

				//位移同式累加与几何源帧每帧只处理一次（首批内做）
				if (bi != 0)
					continue;
				// 位移同式累加：缺位移源帧贡献零（线性叠加语料恒同网格，节点数
				// 一致；不一致源帧按防御跳过——跨模型语料不叠加错位位移）
				const std::vector<MxPostStruct::Vec3>* srcDisp = bridge.corpus->displacementFor(frameId);
				if (srcDisp != nullptr && !srcDisp->empty())
				{
					if (!hasDisp)
					{
						summedDisp.assign(srcDisp->size(), MxPostStruct::Vec3{});
						hasDisp = true;
					}
					if (srcDisp->size() == summedDisp.size())
						for (std::size_t di = 0; di < summedDisp.size(); ++di)
						{
							summedDisp[di].x += (*srcDisp)[di].x * ratio;
							summedDisp[di].y += (*srcDisp)[di].y * ratio;
							summedDisp[di].z += (*srcDisp)[di].z * ratio;
						}
				}
				if (geometrySourceFrame < 0)
				{
					geometrySourceFrame = frameId;
					sourceTime = frameTimeOf(*bridge.q, frameId);
				}
			}

			//合量目标：叠加后分量的模（三个分量块与它同批，见 formBatches）
			for (int ti : batch)
			{
				const QList<int>& comps = plan.magnitudeSources.at(ti);
				if (comps.size() != 3 || dropped.contains(ti))
					continue;
				QHash<int, double> mag;
				if (dropped.contains(comps.at(0)) || dropped.contains(comps.at(1)) || dropped.contains(comps.at(2))
					|| !deriveMagnitude({ sums.value(comps.at(0)), sums.value(comps.at(1)), sums.value(comps.at(2)) }, &mag)
					|| mag.isEmpty())
				{
					dropped.insert(ti);
					skipped << targetLabel(plan.targets.at(ti));
					continue;
				}
				sums.insert(ti, mag);
			}
			//本批转块，累加器随之释放
			for (int ti : batch)
			{
				if (dropped.contains(ti))
					continue;
				blocks << makeBlock(plan.targets.at(ti), sums.value(ti), refMd);
			}
		}
		progress.setValue(frameRatios.size() * readCount);
	}

	reportSkipped(def.name, skipped);
	if (report != nullptr)
	{
		report->targetCount = blocks.size();
		report->skipped = skipped;
	}
	if (appendDerivedBlocks(bridge.corpus, def.name, geometrySourceFrame, sourceTime, blocks,
		ctx.var, ctx.compo, hasDisp ? &summedDisp : nullptr) < 0)
	{
		rollback();
		return fail(QString::fromUtf8("物化派生帧失败。"));
	}
	return true;
}

	bool mPostDerivedCaseEngine::generateScalar(const DerivedCaseDefinition& def,
		const GenerateContext& ctx, int sourceFrame, QString* errMsg)
	{
		const auto fail = [errMsg](const QString& message)
		{
			if (errMsg != nullptr)
				*errMsg = message;
			return false;
		};

		if (def.name.trimmed().isEmpty() || ctx.postName.trimmed().isEmpty() || sourceFrame <= 0)
			return fail(QString::fromUtf8("生成上下文无效，请确认已打开后处理结果并显示结果帧。"));
		if (ctx.var.trimmed().isEmpty() || ctx.var == QStringLiteral("SolidColor"))
			return fail(QString::fromUtf8("请先在云图中选择结果变量。"));
		if (def.scalarOp == 3 && qFuzzyIsNull(def.scalarValue))
			return fail(QString::fromUtf8("除数不能为 0。"));

		const BridgeSession bridge = bridgeSessionOf(ctx.postName);
		if (!bridge.valid())
			return fail(QString::fromUtf8("生成上下文无效，请确认已打开后处理结果。"));
		if (nativeCaseNames(*bridge.q).contains(def.name))
			return fail(QString::fromUtf8("派生工况名称与分析工况重名，请修改名称。"));

		//再生成语义：先清同名旧派生帧（墓碑、帧号不复用）
		bridge.corpus->removeDerivedCase(def.name.toStdString());
		const auto rollback = [&bridge, &def]()
		{
			bridge.corpus->removeDerivedCase(def.name.toStdString());
		};

		if (!readSourceFrame(ctx, sourceFrame))
		{
			rollback();
			return fail(QString::fromUtf8("读取结果分量失败：帧%1。").arg(sourceFrame));
		}
		int varType = -1;
		const QHash<int, double> source = registeredFrameValues(*bridge.q, sourceFrame, &varType);
		if (source.isEmpty())
		{
			rollback();
			return fail(QString::fromUtf8("来源帧无结果数据：帧%1。").arg(sourceFrame));
		}

		//逐值计算（每次生成从源帧现算——无旧链"重复生成叠加"问题，免备份机制）
		QHash<int, double> computed;
		for (auto it = source.constBegin(); it != source.constEnd(); ++it)
		{
			double v = it.value();
			switch (def.scalarOp)
			{
			case 0: v += def.scalarValue; break;
			case 1: v -= def.scalarValue; break;
			case 2: v *= def.scalarValue; break;
			case 3: v /= def.scalarValue; break;
			}
			computed[it.key()] = v;
		}

	//运算产出单帧物化（族6 重接：放弃旧"写回源帧"——V2 渲染链读不到）；位移
	//取源帧原值（标量运算只改值不改位移，显示形态与源帧一致，2026-11-20 起随
	//物化登记）
	if (appendDerivedValues(bridge.corpus, def.name, sourceFrame,
		frameTimeOf(*bridge.q, sourceFrame), ctx.var, ctx.compo, qMax(varType, 0), computed,
		bridge.corpus->displacementFor(sourceFrame)) < 0)
		{
			rollback();
			return fail(QString::fromUtf8("物化派生帧失败。"));
		}
		return true;
	}

QString mPostDerivedCaseEngine::generatedFeedback(const QString& caseName, const GenerateReport& report,
	bool langEn, const QString& kindCn, const QString& kindEn)
{
	QString text = langEn
		? QStringLiteral("Derived case \"%1\" generated (%2 result components, single %3 frame); cloud view switched to it.")
			.arg(caseName).arg(report.targetCount).arg(kindEn)
		: QString::fromUtf8("已生成派生工况\"%1\"（%2 个变量分量，单帧%3），云图已切换显示。")
			.arg(caseName).arg(report.targetCount).arg(kindCn);
	if (!report.skipped.isEmpty())
		text += langEn
			? QStringLiteral(" %1 results could not be read and were skipped; see the output window.")
				.arg(report.skipped.size())
			: QString::fromUtf8("另有 %1 项读取不了已跳过，详见输出窗。").arg(report.skipped.size());
	return text;
}

bool mPostDerivedCaseEngine::confirmDerivedMemory(QWidget* parent, qint64 estimatedBytes, int targetCount)
{
	const qint64 mb = 1024 * 1024;
	const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
	const QString title = isChinese ? QString::fromUtf8("派生工况内存预估")
									: QStringLiteral("Derived Case Memory Estimate");
	if (estimatedBytes >= 4096 * mb)
	{
		QMessageBox::information(parent, title,
			isChinese
				? QString::fromUtf8("即将生成 %1 个变量分量的结果，预计占用内存约 %2 GB，超出上限（4 GB），已取消生成。")
					.arg(targetCount).arg(static_cast<double>(estimatedBytes) / static_cast<double>(1024 * mb), 0, 'f', 1)
				: QStringLiteral("About to generate %1 result components with an estimated %2 GB of resident memory, above the 4 GB limit; generation was cancelled.")
					.arg(targetCount).arg(static_cast<double>(estimatedBytes) / static_cast<double>(1024 * mb), 0, 'f', 1));
		return false;
	}
	if (estimatedBytes < 512 * mb)
		return true;
	return QMessageBox::question(parent, title,
		isChinese
			? QString::fromUtf8("即将生成 %1 个变量分量的结果，预计占用内存约 %2 MB。\n模型较大时生成会比较慢，是否继续？")
				.arg(targetCount).arg(static_cast<double>(estimatedBytes) / static_cast<double>(mb), 0, 'f', 0)
			: QStringLiteral("About to generate %1 result components with an estimated %2 MB of resident memory.\nGeneration may be slow on large models. Continue?")
				.arg(targetCount).arg(static_cast<double>(estimatedBytes) / static_cast<double>(mb), 0, 'f', 0),
		QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) == QMessageBox::Yes;
}

}
