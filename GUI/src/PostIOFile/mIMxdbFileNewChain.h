// mxdb 导入的新链调用收口（桥翻译 + 搬运层）。D 阶段（2026-11-11）旧链退役后，
// 这里是 mIMxdbFile1（经典多文件）与 mMxdbThread（601/602 单文件）共用的导入
// 构建入口：MxNewChainSession 跨调用持有初始帧桥模型+内容哈希。X1 1d-C 起
// session-only：只翻译积累 V2 会话数据面（桥会话/帧表/集合存储），不再投影任何
// db 产物；旧投影层"H2 无法识别单元类型"弹窗检测随之降级为通用失败（known-diff
// 已登记）。开关（MXPOST_SOURCE）与影子会话随旧链退役下课——三态对账历史产物
// 归档于 .superpowers/sdd/2026-11-09-p2p3-campaign/。
#pragma once
#include "miofile_global.h"

#include "MxdbReaderCore/MxdbModelData.h"
// MxdbProductLine 枚举的出处（MxdbModelData.h 不含它）；照 PSB MxValueSource.h
// 同款引用
#include "MxdbReaderCore/MxdbReaderBase.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>

namespace postbridge
{
	struct MxPostModel;
	class PostCorpusQuery;
	class PostSetStore;
}

namespace MIOFile
{
	// X1 1d-B（P4-b 收口）：懒读器变量元信息——db 退役后 mIMxdbFile1 read* 族
	// 的变量信息源。字段与 PostData::PostVariableInfo 一一对应（QString 形态），
	// 从导入会话的 PSB FrameVariableMetadata 转换而来；PostData 数据族退役
	//（X1 步骤 3）后本结构继续存活。
	struct MIOFILE_EXPORT MxFrameVarInfo
	{
		int resultType = 0;
		QString varName;
		int varType = 0;          // 0 节点域 / 1 单元域
		int varCount = 0;
		int nCompo = 0;
		bool isMag = false;
		long long varByte = 0;    // 值区偏移（按偏移直读的快路径用，与 _varByte 同源）
		QStringList compoNames;
		QHash<QString, bool> compoComplex;
		QList<int> varLayer;              // 每形状层数
		QList<QStringList> varLayerNames1; // 每形状的层名表
		QStringList varLayerNames;         // 摊平层名
	};

	// X1 1d-B：帧条目——帧文件 + 工况名/时间（曲线族消费，等价旧 PostFrameInfo
	// 的 _frameFile/_frameCase/_frameTime）+ 变量表。帧号 = 下标+1；失败/跳帧槽位
	// file 为空串（与 db 缺帧 1:1，读取方按查无处理）。
	struct MIOFILE_EXPORT MxFrameEntryInfo
	{
		QString file;
		QString caseName;
		double frameTime = 0.0;
		int frameNum = 0;    // 帧号（=下标+1，曲线族 cname/帧过滤消费，等价 _frameNum）
		QList<MxFrameVarInfo> vars;
	};

	// X1 1d-B：帧表登记处（与桥会话登记表同款双键+同一名字解析口径，见
	// findPostCorpusQuery 注释）。导入完成侧
	// 在 storePostBridgeSession 旁一并登记；同库重导入时 storePostBridgeSession
	// 会同步清掉本表旧条目（两表同生命周期）。无登记=false（fail-soft）。
	MIOFILE_EXPORT void storePostFrameTable(const QString& postFile, const QString& postName,
		QVector<MxFrameEntryInfo> table);
	MIOFILE_EXPORT bool findPostFrameTable(const QString& postName, QVector<MxFrameEntryInfo>& out);
	// 单帧领取（帧号越界/空槽=false）
	MIOFILE_EXPORT bool findPostFrameEntry(const QString& postName, int frame, MxFrameEntryInfo& out);


	// X1 1c（P4-b 收口）：db→V2 桥会话登记表换名键。原 db 指针键随身份系统
	// 换键退役——登记与查找都以后处理条目名（postName）为准；导入完成侧
	// storePostBridgeSession 以库文件名+库名双键登记同一会话（两键指向同一份，
	// 面板侧拿到的名字既有文件名形态也有 baseName 形态，双键让任一形态都能
	// 查到），findPostBridgeSession/findPostCorpusQuery 按传入名直查。会话以
	// 不透明 shared_ptr<void> 过手（真类型=postbridge::PostCorpus，P4-b T0 起
	// 住 PostSourceBridge 仓，完整定义随 BasicData 安装树 PostBridge/PostCorpus.h
	// 对消费方可见——PostIOFile 公共头不引渲染依赖面）。强持有：会话生命周期
	// 随登记存活（MxNewChainSession 是导入方法局部对象，弱持有=导入结束会话即亡）；
	// 同库重导入=覆盖释放旧会话
	MIOFILE_EXPORT void storePostBridgeSession(const QString& postFile, const QString& postName,
		std::shared_ptr<void> session);
	MIOFILE_EXPORT std::shared_ptr<void> findPostBridgeSession(const QString& postName);

	// X1 1c：登记表发放面——q 薄壳句柄（postbridge::PostCorpusQuery，值/节点/
	// 部件/帧四族只读查询；构造见 PostSourceBridge PostCorpusQuery.h）。
	// 名字解析口径（桥会话/帧表/集合存储三张登记表的 find 族共用，2026-11-26 改）：
	//   点名=按名直查，查无即空句柄（不回落）；
	//   空名=当前模型绑定的结果名（currentModelPostName），得出名字后按点名处理；
	//   解析不出名字（前处理上下文/当前模型无绑定/非 GUI 线程）才取登记表首条
	//   （键序最小者，单结果会话的既有口径）。
	// 原口径"空名恒取登记表首条"在多结果并存时，让没有点名语境的消费方（后处理
	// 模型树重建、测量/截面/曲线提取等面板）读到键序最小的那个结果——后导入的
	// 模型树显示先前模型内容的根因。
	// 无登记（未导入/会话构建失败）=空句柄（fail-soft，调用方按 q.valid() 判）。
	MIOFILE_EXPORT std::shared_ptr<postbridge::PostCorpusQuery>
		findPostCorpusQuery(const QString& postName);

	// 当前模型绑定的结果名（空名查询的缺省解析源，见上方名字解析口径）：当前
	// 视口模型为后处理模型时，优先取当前后处理视口绑定的结果名；当前视口未绑名
	// （动画等派生视口）时取模型内首个已绑定结果的后处理视口。前处理上下文/
	// 无绑定/非 GUI 线程（视口状态不可读）=空串。调用方要的是"当前模型的结果"
	// 而手上没有现成结果名时，显式传它的返回值，不要传空串
	MIOFILE_EXPORT QString currentModelPostName();

	// 结果语料的模型持有登记（2026-11-26）：导入完成把结果名绑到模型视口时经
	// retainPostResultForModel 登记（模型→结果名）；后处理模型删除时经
	// releasePostResultsOfModel 释放——该结果名已无任何模型持有时，三张登记表
	// （桥会话/帧表/集合存储）里属于它的条目一并移除，语料内存随模型回收；同一
	// 结果被多个模型持有（同文件导入多次）时全部释放后才移除。
	// 释放只移除"仍是持有时那个会话对象"的条目：同名结果此后被重新导入（会话
	// 对象换代）时，旧持有不会误删新会话。导入链未产出桥会话的结果无条目可删，
	// 登记与释放均为空操作。
	// postResultRetainingModelIDs 列出仍持有结果的模型ID：模型被绕开删除漏斗直接
	// 清掉时（会话恢复开始时清空全部旧模型）不会走到 release，GUI 侧在下一次
	// 登记（bindPostResultToModel）前据此找出已不存在的模型补一次释放
	MIOFILE_EXPORT void retainPostResultForModel(const QString& postName, int modelDataID);
	MIOFILE_EXPORT void releasePostResultsOfModel(int modelDataID);
	MIOFILE_EXPORT QVector<int> postResultRetainingModelIDs();

	// X1 件 2：postRegistryNameOf 过渡 inline 随 db 库族退役删（调用面已换名键直传/空串）。
// P4-b 活跃组 T3c：集合五族会话存储发放面（postbridge::PostSetStore，PSB
// 9e9d323——旧 db 五张集合哈希的 std::map 对应物，含整表 get/set、按名
// insert/remove、typeOf 判定）。每个后处理会话一份。X1 1c 起键=postName（与
// 桥会话登记表同款双键+同一名字解析口径）。X1 1d-C：导入链 session-only 化后集合
// 随导入完成侧直投（makeSetStore→storePostSetStore），旧"首次 find 折回 db
// 播种"段已删。重导入失效：storePostBridgeSession 清旧储。无登记=空句柄
// fail-soft。
MIOFILE_EXPORT std::shared_ptr<postbridge::PostSetStore>
	findPostSetStore(const QString& postName);
MIOFILE_EXPORT void storePostSetStore(const QString& postFile, const QString& postName,
	std::shared_ptr<postbridge::PostSetStore> store);

// 导入会话：跨调用持有初始帧桥模型（结果帧治理模型/网格基）+内容哈希。
// X1 1d-C 起 session-only：只翻译积累 V2 数据面，不投影 db。
class MxNewChainSession
{
public:
	MxNewChainSession();
	~MxNewChainSession();
	MxNewChainSession(const MxNewChainSession&) = delete;
	MxNewChainSession& operator=(const MxNewChainSession&) = delete;

	// 初始帧：translateModel + 内容哈希（重导时旧 V2 登记/会话缓存失效）。
	// X1 1d-C：投影层退役——只做桥翻译，失败仅剩翻译异常（通用失败语义）。
	bool projectInitial(const MxdbReader::MxdbInitialFrame& frame);

	// 结果帧：帧元数据翻译 + 治理模型判定（变拓扑帧重译），成功帧语料积累。
	// X1 1d-C：投影层退役——值 chunks（translateFrameVariables）是投影层专用
	// 的值翻译产物，随投影删除；V2 值层按帧文件+varByte 直读。
	bool projectResult(const MxdbReader::MxdbResultFrame& frame,
		const QString& frameFile, int frameIndex);

	// 产品线交给会话：openFileStatus 探测出隐式/显式（mIMxdbFile1 的
	// _productLine）后、首次 makeBridgeSessionOpaque 之前调用。产品线随
	// PostCorpus 构造透传给值层——值层按需重开帧文件取值时按它选读器；显式
	// v05/v06 值区单精度且分量布局与隐式不同，不传则值层按隐式读器错位取值。
	// 不调用=隐式（既有行为不变）；已装配会话后调用会作废重建（防误用兜底）
	void setProductLine(MxdbReader::MxdbProductLine line);

		// T8（P4-a）：V2 桥会话供给。导入期（projectInitial/projectResult）顺带
		// 积累 V2 数据面——初始帧桥模型 shared 持有+逐帧治理模型/帧元数据/帧文件
		//（仅成功帧登记，与 live db 在场帧 1:1，"与旧链 1:1 对账基线"同口径）；
		// 本访问器惰性一次构建 postbridge::PostCorpus 并缓存（重复调用同对象；
		// 同会话重导 projectInitial 时失效重建）。未导入/数据缺失=null（fail-soft，
		// 不影响已投影完成的旧链 db 产物）
		std::shared_ptr<void> makeBridgeSessionOpaque();

	// X1 1d-B：帧表导出（与 makeBridgeSessionOpaque 同源 bridgeFrames）——
	// 帧文件 + PSB 帧元数据（工况/时间/变量表）转 GUI 侧 MxFrameEntryInfo，
	// 供 storePostFrameTable 登记后由懒读器按名领取（db 退役的元数据替身）
	void exportFrameTable(QVector<MxFrameEntryInfo>& out) const;

	// X1 1d-C：集合四桶导出——从初始帧桥模型按旧投影层 buildSets 同款规则
	// 构建 PostSetStore（partSets 恒空，与旧 db 侧逐位等价），导入完成侧经
	// storePostSetStore 直投入册（集合数据流不再经过 db）。未导入/目录缺失
	// =空句柄（fail-soft）
	std::shared_ptr<postbridge::PostSetStore> makeSetStore() const;

	private:
		struct Impl;
		std::unique_ptr<Impl> _impl;
	};

}
