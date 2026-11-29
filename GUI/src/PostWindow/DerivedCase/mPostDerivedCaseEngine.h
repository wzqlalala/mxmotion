#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "mpostwindow_global.h"
#include "DerivedCase/mPostDerivedCaseTypes.h"

#include <QHash>
#include <QList>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <functional>

class QWidget;

namespace PostData
{
}

namespace PostWindow
{
	/*
	* 派生工况生成引擎（2026-11-12 派生工况开发计划批次A1：步序列先行，包络
	* 批次B 接入同款骨架；2026-11-19 corpus 独立桥重接——X1 db 库族退役后物化
	* 与读回两侧全部换桥会话；2026-11-25 线性叠加/包络改全变量物化）。
	*
 * 职责：store 定义 → 按行解析来源（原生行：帧号或 工况+帧名 反查文件帧；派生行：
 * 被引用工况已生成的派生帧，没按当前要的变量生成过就先自动生成）→ 取值（文件帧经
 * readCloudData 登记后从 q 读回；派生帧读 corpus 值块）→ 值×缩放 → postbridge::
 * PostCorpus::appendDerivedFrame 物化为派生工况帧（几何治理模型共享自源帧）。corpus
 * 为唯一物化落点——会话经 findPostBridgeSession 名键领取（不走 postBridgeCorpusOf：
 * 那面带 v2 开关门，缺省环境恒空，唯一落点不能被门住）。
	*
	* 全变量物化（2026-11-25）：线性叠加与包络生成的派生工况含来源帧全部可读的
	* 变量×分量（一帧多块，块身份=变量+分量），生成后可在派生工况上自由切变量。
	* 步序列与标量运算仍只物化云图当前变量一块——步序列是"帧数×变量数"的内存
	* 量级，标量运算只改当前变量的值。
	*
	* 口径（计划 D5 修订，HyperView 行为）：不建独立视口——物化帧登记进 corpus
	* 派生工况（工况分组不枚举、derivedCaseNames 枚举），生成面板随后经云图面板
	* 工况下拉切换查看/帧滑条播放；引擎不做任何视口/下拉操作（尾段刷新归面板）。
	*/
	class MPOSTWINDOW_EXPORT mPostDerivedCaseEngine
	{
	public:
		/*
		* 物化目标：一个"变量+分量"的身份，外加取值用的层名与复部模式。
		*/
		struct VariableTarget
		{
			QString var;						//变量名
			QString compo;						//分量名（空=整变量标量场）；含 GUI 追加的伪分量
			QString layer;						//取值层名（空=无层）
			QString complexMode;				//取值复部模式（空=实部）
			bool pseudo = false;				//伪分量：不在元数据分量表里（Mag 等）
			int varType = 0;					//值域 0 节点/1 单元
		};

		//生成上下文（面板 resolveContext 后组装；变量身份取当前云图视口 guidata）
		struct GenerateContext
		{
			QString postPathName;				//结果名（读数失败文案缀注用；读数本身按 postName 直查）
			QString postName;					//结果数据名（桥会话名键，读数与物化两侧共用）
			QString var;						//云图变量名（非 SolidColor）
			QString compo;						//分量名（可空）
			QString layer;						//层名（可空）
			QString complexMode;				//复数模式（可空）
			QWidget* progressParent = nullptr;	//进度框父窗口（生成面板）
			//全变量物化的目标集。空=按来源帧元数据枚举；嵌套生成（依赖预生成）由
			//上层传入，保证被引用工况按外层要的变量生成
			QList<VariableTarget> targets;
			//内存预检（枚举并探测目标之后、清旧帧之前调用）：estimatedBytes=全部
			//值块常驻内存的预估，targetCount=目标数。返回 false=放弃生成（此时
			//还没动已生成的结果）。空=不预检
			std::function<bool(qint64 estimatedBytes, int targetCount)> memoryConfirm;
		};

		/*
		* 生成结果的可选回执：目标数与被跳过的目标（读不出来的变量、派生来源
		//没有的变量）。面板的成功提示与输出窗汇总提示消费；不需要时传空。
		*/
		struct GenerateReport
		{
			int targetCount = 0;			//实际物化的块数
			QStringList skipped;			//被跳过的"变量 分量"（已另经输出窗提示）
		};

		/********************全变量目标枚举的纯函数（无头单测覆盖）********************/

		/*
		* 来源帧"变量→可选分量"表的交集：顺序照首个来源的变量序与分量序；后续
		* 来源缺整个变量或某个分量时剔除。sources 为空返回空表。
		*/
		static QList<QPair<QString, QStringList>> intersectVariableCompos(
			const QList<QList<QPair<QString, QStringList>>>& sources);

		/*
		* 目标层名：云图当前层在该变量层表里就用它，不在（或云图未选层）取首层，
		* 无层返回空。一期每个变量只物化一个层（块上记录层名，显示链据此提示
		* "切层不生效"）。
		*/
		static QString resolveLayerName(const QStringList& variableLayers, const QString& cloudLayer);

		//目标复部模式：复数变量沿用云图当前模式（空=实部），非复数变量恒空
		static QString resolveComplexMode(bool complexVariable, const QString& cloudComplex);

		/*
		* 三分量合量：三张表键的交集上逐键 sqrt(Σv²)。线性叠加的 Mag 块由它从
		* 叠加后的三个分量块算出（叠加后分量的模），不再把各源的 Mag 线性相加
		*（系数一正一负时会算出负的模）。分量表不是三张返回 false，out 不动。
		*/
		static bool deriveMagnitude(const QList<QHash<int, double>>& components,
			QHash<int, double>* out);

		/*
		* 步序列生成：按行解析来源 → 逐来源取值×缩放 → appendDerivedFrame（工况名=
		* def.name，每来源行一帧；帧名由 q 侧"工况内序号"规则生成——corpus 元数据无
		* 帧名字段）。
		* allDefs 传该模型桶全 kind 定义集：解析派生来源行要查被引用的定义。引用别的
		* 派生工况时读它已生成的帧，不展开它的定义（见类注）。
		* 来源解析全部完成后才清自己的旧帧——解析失败不动已生成的结果。
		* 再生成语义：removeDerivedCase(def.name) 清旧帧（旧帧墓碑、帧号不复用）。
		* 返回 false 时 errMsg 回带原因（上下文无效/待配置/来源不可用/读数失败/
		* 用户取消）；取值阶段的失败与取消均已回滚本次登记的全部派生帧。
		* 只物化云图当前变量一块（ctx.var/ctx.compo），不做全变量。
		*/
		static bool generateSteps(const DerivedCaseDefinition& def,
			const QList<DerivedCaseDefinition>& allDefs, const GenerateContext& ctx,
			QString* errMsg = nullptr);

		/********************包络归约（批次B；纯函数，无头单测覆盖）********************/

		/*
		* 流式归约运行态：调用方在逐帧循环内持本结构喂入（帧数据读入即弃，
		* 内存 O(1) 帧 × 2 数组，不做 N 帧驻留）。min/max 双数组为 Min/Max/
		* Extreme/Range 四类型共同基底；来源帧索引（喂入序 0 基）随极值更新，
		* 供后续"极值来源可视化"增强消费（信息标签/探测探针）。
		*/
		struct EnvelopeAccumulator
		{
			QHash<int, double> minByKey;		//每键运行最小
			QHash<int, double> maxByKey;		//每键运行最大
			QHash<int, int> minSourceByKey;	//每键最小值来源帧（喂入序）
			QHash<int, int> maxSourceByKey;	//每键最大值来源帧（喂入序）
			int fedFrames = 0;					//已喂入帧数
			bool keysIntersected = false;		//喂入中发生过键域收缩（帧键域不一致提示用）
		};

		/*
		* 喂入一帧（缩放后键值）：首帧建立键域；后续帧与运行域取交集（不在本帧的
		* 键剔除并置 keysIntersected，避免脏数据静默），域内键更新运行极值。
		* 返回 false=交集已空（含首帧空数据），归约无可行结果。
		*/
		static bool envelopeFeed(EnvelopeAccumulator& acc, const QHash<int, double>& frameValues);

		/*
		* 按类型产出最终包络值：0 Min / 1 Max（默认）/ 2 Extreme（绝对值最大者取
		* **原值**，非绝对值；|max|==|min| 并列取 max 侧）/ 3 Range（极差）——
		* 与 DerivedCaseDefinition::envelopeType 对应。
		*/
		static QHash<int, double> envelopeReduce(const EnvelopeAccumulator& acc, int envelopeType);

		/*
		* 包络生成（全变量）：按行解析来源 → 枚举目标（来源帧"变量×分量"的交集）
		* → 逐来源、逐目标取值×缩放喂入归约 → 单帧多块 appendDerivedFrame（工况名=
		* def.name，几何治理模型共享自首个成功喂入的源帧）。伪分量（Mag 等）在包络
		* 里是普通的标量场：读各源的值归约，逐节点取各源模的极大极小。
		* 目标集口径：读不出来的目标跳过并提示（云图当前变量读不出来仍整体失败）；
		* 被引用的派生工况没有的变量剔除并提示（引用步序列时只剩它的生成变量）。
		* 键域收缩经输出窗提示（非致命）；其余口径同 generateSteps（allDefs 传全
		* kind 定义集/再生成清旧帧/进度可取消/失败与取消回滚）。
		*/
		static bool generateEnvelope(const DerivedCaseDefinition& def,
			const QList<DerivedCaseDefinition>& allDefs, const GenerateContext& ctx,
			QString* errMsg = nullptr, GenerateReport* report = nullptr);

		/*
		* 线性叠加生成（全变量）：按行解析来源（口径同 generateSteps，allDefs 传全
		* kind 定义集）→ 枚举目标 → 同帧系数相加并钳制在 ±10000 → 逐帧、逐目标取值
		* ×系数累加 → 单帧多块 appendDerivedFrame（工况名=def.name，几何治理模型
		* 共享自首帧）。
		* Mag 块：变量基础分量恰好 3 个且非复数结果时，不读各源的 Mag，由叠加后的
		* 三个分量块取合量（叠加后分量的模）；其余情形照旧把 Mag 当标量线性叠加。
		* 目标集口径同 generateEnvelope。
		* 族6 重接路径：结果不再写回源云图首帧（V2 渲染链读不到），物化派生帧
		*（可见/可播放/可被其它定义引用）。其余口径同 generateSteps（再生成清
		* 旧帧/进度可取消/失败与取消回滚）。
		*/
		static bool generateLinearSuperposition(const DerivedCaseDefinition& def,
			const QList<DerivedCaseDefinition>& allDefs, const GenerateContext& ctx,
			QString* errMsg = nullptr, GenerateReport* report = nullptr);

		/*
		* 标量运算生成（corpus 独立桥重接新增，2026-11-19）：sourceFrame=源云图
		* 当前帧；def.scalarOp/scalarValue 逐值计算（0 + / 1 - / 2 * / 3 /，除零
		* 拒绝）→ 单帧 appendDerivedFrame（工况名=def.name，几何治理模型共享自
		* 源帧）。旧链"写回源帧+备份原始值防重复叠加"随族6 缺口一并退役——派生
		* 帧物化每次都从源帧现算，天然无叠加问题。其余口径同 generateSteps。
		* 只物化云图当前变量一块，不做全变量。
		*/
		static bool generateScalar(const DerivedCaseDefinition& def,
			const GenerateContext& ctx, int sourceFrame, QString* errMsg = nullptr);

		/*
		* 统一读数器（批次C 自线性叠加 slot_generateLinear 收敛提取，生成链共用）：
		* 读云图当前变量（ctx.var/ctx.compo）。X1 件2 后新格式 mIMxdbFile1 为唯一
		* 供源（含 ElementNodalForce 四参特判）。
		* 读数成功时 readCloudData 尾部已把该帧值选择登记进桥会话，调用方随后经
		* q 登记值面读回数值（与显示链同径同值）。失败落输出窗并返回 false
		*（比线性叠加旧"旧格式失败仅报告继续"更严——坏数据不再静默进结果）；
		* quiet=true 时不落输出窗（全变量生成的目标探测用：读不出来的目标由
		* 引擎汇总提示一次）。
		*/
		static bool readSourceFrame(const GenerateContext& ctx, int frameId, bool quiet = false);

		/*
		* 按目标读数（全变量生成逐目标取值用）：readSourceFrame 的带层名/复部
		* 模式的形态，口径同上。
		*/
	static bool readTargetFrame(const GenerateContext& ctx, int frameId,
		const VariableTarget& target, bool quiet = false);

	/*
	* 内存预检的缺省实现（生成面板把 ctx.memoryConfirm 指向它）：预估常驻内存
	* 不到 512MB 直接放行；512MB～4GB 弹确认；4GB 及以上提示后拒绝（按取消处理，
	* 此时还没动已生成的结果）。
	*/
	static bool confirmDerivedMemory(QWidget* parent, qint64 estimatedBytes, int targetCount);

	/*
	* 生成成功后的面板提示（线性叠加/包络面板共用）："已生成派生工况"X"（N 个
	* 变量分量，单帧叠加/包络），云图已切换显示。"；有跳过的目标时缀一句，明细
	* 在输出窗。
	*/
	static QString generatedFeedback(const QString& caseName, const GenerateReport& report,
		bool langEn, const QString& kindCn, const QString& kindEn);
	};
}
