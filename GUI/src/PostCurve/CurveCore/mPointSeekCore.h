#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 三维寻点核心（CurveCore，纯逻辑无 GUI 依赖，R47/T47-1；
// R58/T58-1 网格感知语义重构）
//
// 三维数值页（mPointSeek3DPage）寻点导航的算法单一实现：输入一条三维曲线的
// 点集（x/y/z 三列等长，N 点）与网格形状（rows×cols，行主序摊平
// i=行*cols+列；取节点 series.plot3dRows/Cols，见 CurveDefine.h），输出各列
// 步进/全局极值/极值列全局最大最小切换/局部峰谷/列可用性，供页面接线消费；
// 无 GUI 依赖，可离屏单测（workspace tools/pointseektest）。
//
// 语义对齐 HyperGraph 三维数值交互（用户提供的 HG 文档 §3.1 端点与逐点
// 导航/§3.3 局部极值=数值的峰谷；20261119 用户四项拍板，R58 需求文档；
// **本拍板推翻 T47-3 20261117"峰谷=X/Y 坐标自身"口径**——峰谷一律=高度 Z
// 按方向行/列内判定；CurveReadMe §5.13.1 R47 条 R58 增补见 T58-3）：
//   - 网格判据：rows>0 && cols>0 && rows*cols==点数 → 网格模式；否则退化为
//     单行序列（rows=1/cols=N 语义——曲线类型 plot3dType==1 天然
//     rows=cols=0 即此；非网格退化数据按数据索引序兜底，20261119 拍板）。
//   - 有效点：三坐标均 finite（qIsFinite；NaN/±inf 任一即 NaN 断口点，
//     不可寻/不可停驻/不判峰谷——对齐 R40/定义曲线弹窗修订四非有限值口径）。
//     全部接口只在有效点上产出结果。
//   - 局部峰谷（R58 新口径）：**Z 值按方向、行/列内**——X 方向峰=该点 z
//     严格大于本行左/右邻（c-1/c+1 同行），Y 方向峰=严格大于本列上/下邻
//     （r-1/r+1 同列）；行/列边界=该侧邻点不存在（端点单侧）；邻点非有限=
//     该侧不存在（既有 NaN 断口口径）；平台值不判峰（严格大于口径）；谷=
//     严格小于镜像；候选点恒为有效点。单行序列 X 方向=整条曲线（与既有
//     曲线类型行为兼容）、无 Y 方向。
//   - 极值列首行 ◄► 全局最大/最小切换（T58-4 20261119 交付后拍板⑤，替代
//     T47-2 极值点集切换口径——extremumPointSet 及其行内扫描助手随拍板
//     退役删除）：►=当前在全局最大→跳全局最小，否则→跳全局最大；◄=当前
//     在全局最小→跳全局最大，否则→跳全局最小；未寻点/无效下标=方向入口
//     （►落全局最大/◄落全局最小）；并列最值取下标最小者（globalMax/
//     MinIndex 既有口径）；无有效点返回 -1。
//   - 步进序（R58；20261119 拍板退役 T47-1 坐标升序稳定排序步进序；T58-4
//     起极值列退出 stepSeek=首行 ◄► 改全局切换，见上）：X 列=曲线类型
//     （plot3dType==1）按有效点下标升序（T47-3 不变）/网格=本行内 ±1 步进
//     （Y 固定，行界止步）/单行退化=下标升序；Y 列=网格=本列内 ±cols 步进
//     （X 固定，列界止步；曲线类型整列禁用，防御返回 -1）/单行退化=下标
//     升序。止于端点不环绕。**拍板⑥勘误（20261119 用户复述）：T58-5 曾按
//     拍板⑥把网格类两列步进出口互换，系误拍板——T58-6 撤销互换恢复"每列
//     管各坐标"原口径（即本条表述），留痕。**
//   - 方向最近峰/谷（R58 新口径 nearestValueExtremum）：在当前点所在行/列
//     内沿 dir 搜索最近 Z 峰/谷；不跨行/列——本行/列该方向无候选返回 -1
//     原地不动（不环绕）；对齐 HG §3.3"向指定方向查找下一个局部峰/谷"。
//   - 全局极值：该坐标在**有效点**中的最大/最小点（并列取下标最小者=取首；
//     NaN 断口点不入候选——落点必须可寻/可渲染）。
//   - 列可用性：点数<2 或该坐标全部 finite 值极差==0（全程恒值）→ 整列禁用
//     （页面按此启停按钮列；曲线类型 Y 列固定禁用口径不变；拍板⑥勘误
//     T58-6 起网格类 X/Y 列门控恢复按本列作用坐标判定——见 columnEnabled）。
// 精度约定：算法全程 double 域（qIsFinite/直接比较，不做 float 收缩）；
//   消费方（模型 series 数据/表格 'f',4 格式化）同为 double 口径。
//
// 两阶段退役（R58/T58-1 → T58-2）已完成收尾：旧 API（7 参 stepSeek/
// nearestExtremum/4 参 extremumPointSet/localPeakIndices/localValleyIndices）
// 已随 T58-2 页面切换新 API 同笔删除（20261119 R58 需求拍板；坐标升序稳定
// 排序步进序与坐标自身峰谷语义一并退役，无任何调用方残余）。现行 API=本头
// 文件的新网格感知签名（语义见下）。T58-4 二次收尾（R58 交付后拍板⑤，极值
// 列 ◄► 改全局最大/最小切换）：R58 五参 extremumPointSet/私有助手 value
// ExtremumIndicesRowwise/stepSeek 极值列分支随拍板退役删除（nearestValue
// Extremum 单行分支原经 Rowwise 的调用点改直调 valueExtremumIndicesInRow
// 等价改写），grep 零调用残余。T58-5 三次收尾（20261119 拍板⑥两列互换）：
// seekOrder 随步进序退役删除——grep 全仓+套件复核零消费方（R58 起步进/峰谷
// 直接消费 stepSeek/nearestValueExtremum，坐标升序序自 T47-1 步进序退役后
// 无任何调用方，仅套件断言残留），套件 seekOrder 断言同笔清理。T58-6 四次
// 收尾（20261119 拍板⑥勘误，用户复述"T58-5 两列互换系误拍板"）：撤销 T58-5
// 三处互换[stepSeek 网格分支/门控/页面 ∩/U 映射]恢复"每列管各坐标"原口径
// （与 fb909336f 行为等价），seekOrder 退役维持不恢复（仍零消费方），曲线
// 类型口径全程未变。现行 API=本头文件的新网格感知签名（语义见下）。
// =============================================================================

#include "../PostCurveGlobal.h"

//QT
#include <QVector>
#include <QString>

namespace PostCurve
{
	class POSTCURVE_EXPORT mPointSeekCore
	{
	public:
		//列语义（导航按钮三列；CurveCore 无 GUI 依赖，枚举即语义。拍板⑥
		//勘误 T58-6：T58-5 曾按误拍板把两列语义改述为"列名=固定该轴坐标的
		//导航"，本笔撤销恢复"每列管各坐标"原表述）
		enum Column
		{
			ColValue = 0,   //极值列：作用坐标=zData，首行 ◄►=全局最大/最小切换（T58-4 拍板⑤；极值点集切换已退役）
			ColX = 1,       //X轴列：作用坐标=xData，步进序=曲线类型按序号/网格本行内逐点（R58；拍板⑥勘误 T58-6 恢复原口径）
			ColY = 2,       //Y轴列：作用坐标=yData，步进序=网格本列内逐点（R58；拍板⑥勘误恢复；曲线类型整列禁用）
		};

		//方向语义（R58 nearestValueExtremum 用；数值与 Column 的 ColX/ColY
		//对齐便于页面换算[拍板⑥勘误 T58-6 恢复该对齐——T58-5 曾随互换解除]；
		//越界值防御返回 -1）
		enum Direction
		{
			DirX = 1,   //X 方向：峰/谷=本行内左右邻 Z 判定（单行序列=整条曲线）
			DirY = 2,   //Y 方向：峰/谷=本列内上下邻 Z 判定（单行序列无候选恒 -1）
		};

		//点数（三列等长口径的最小值；三列空/不齐时以最短列为准，越界安全）
		static int pointCount(const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs);

		//点 i 是否可寻（下标有效且 x/y/z 均 finite；NaN 断口点不可寻）
		static bool isValidPoint(int i, const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs);

		//【T58-5 退役留痕】seekOrder(column,xs,ys,zs)（原"指定列全点排序"——
		//极值列=下标序/X/Y 列=该坐标升序稳定排序，坐标数据表行序历史口径）
		//随 20261119 拍板⑥同笔退役删除：grep 全仓+套件复核零消费方（坐标
		//数据表行序=页面 refreshTable 直接下标序装配、从不经本 API；步进序
		//R58 起退出坐标升序见 stepSeek）——表格行序/摊平序口径不受影响
		//（exportTableCsv 仍按下标序，见其注释）。拍板⑥勘误（T58-6）只撤
		//互换、不涉本 API——退役维持不恢复

		//全局极值（该坐标在有效点中的最大/最小点，并列取首个）；无有效点
		//返回 -1。R58 语义不变
		static int globalMaxIndex(int column, const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs);
		static int globalMinIndex(int column, const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs);

		//【R58 交付后拍板⑤】极值列首行 ◄► 全局最大/最小切换（T58-4
		//20261119，替代 T47-2 极值点集切换口径——extremumPointSet 随拍板
		//退役删除）：dir>0（►）=当前在全局最大→跳全局最小，否则→跳全局
		//最大；dir<0（◄）=当前在全局最小→跳全局最大，否则→跳全局最小；
		//fromIndex 无效/未寻点=方向入口（►落全局最大/◄落全局最小）；并列
		//最值取下标最小者（globalMax/MinIndex 既有口径）；恒值列（全局最大
		//==最小）防御落并列取首的极值点（单有效值即该点）；无有效点返回 -1。
		//实现=globalMaxIndex/
		//globalMinIndex（ColValue）组合，不引入新扫描
		static int globalExtremumToggle(const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs,
			int fromIndex, int dir);

		//【R58】步进（X/Y 列首行 ◄►；网格感知；极值列 T58-4 起退出本函数
		//——首行 ◄► 改 globalExtremumToggle 单一实现；旧 7 参无 rows/cols
		//stepSeek 已随 T58-2 退役删除）：X 列=曲线类型（plot3dType==1）按
		//有效点下标升序（T47-3 不变，跳过 NaN 断口点）/网格=**本行内** ±1
		//步进跳过非有限、行界止步（Y 固定——对齐 HG §3.1 行内逐点）/单行
		//退化=下标升序（非网格退化数据按数据索引序兜底，20261119 拍板；
		//T47-1 坐标升序稳定排序步进序退役）；fromIndex 无效：dir>0 落结构首
		//（网格=第 0 行首个有效点起按行主序结构序顺延/单行=首个有效点）、
		//dir<0 落结构尾。Y 列=网格=**本列内** ±cols 步进跳过非有限、列界止步
		//（X 固定）；曲线类型（plot3dType==1）整列禁用防御返回 -1（页面不可
		//达口径）；fromIndex 无效：dir>0 落第 0 列首个有效点（列 0 无有效点
		//按列主序结构序顺延）、dir<0 落最后一列末个有效点。无点可寻返回 -1。
		//拍板⑥勘误（20261119 用户复述，T58-6）：T58-5 曾按拍板⑥把本函数
		//网格分支两列互换，系误拍板——本笔撤销恢复本条原口径（与 fb909336f
		//行为等价），留痕
		static int stepSeek(int plot3dType, int rows, int cols, int column,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs, int fromIndex, int dir);

		//【R58】方向最近 Z 峰/谷（◄∩/►∩/◄U/►U；替代已退役删除的旧 API
		//nearestExtremum 坐标自身峰谷——20261119 用户拍板推翻 T47-3，对齐
		//HG 文档 §3.3 局部极值=数值的峰谷）：direction=DirX（候选=X
		//方向本行内 Z 峰/谷）/DirY（=本列内）；在**当前点所在行/列**内沿
		//dir（-1/+1）搜索最近候选（按行内/列内序）；**不跨行/列**——本行/列
		//该方向无候选返回 -1（原地不动，不环绕）；fromIndex 无效（-1/越界/
		//NaN 断口点）：dir>0=第 0 行/列首个候选（空行/列按行/列主序结构序
		//顺延）、dir<0=最后一行/列末个候选；单行序列 X 方向=整条序列（曲线
		//类型既有行为兼容）、Y 方向无候选恒 -1（曲线类型 rows=cols=0 即此）
		static int nearestValueExtremum(int rows, int cols, int direction,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs, int fromIndex, bool peak, int dir);

		//列可用性：点数<2 或该坐标全部 finite 值极差==0（全程恒值/不足两个
		//finite 值）返回 false → 该列整列禁用。R58 语义不变（拍板⑥勘误
		//T58-6 起网格类 X/Y 列门控恢复按本坐标判定，互换路由已撤销）
		static bool coordinateVaries(int column, const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs);

		//三列启停统一口径（T47-2 20261117 用户拍板：曲线类型 Y 列固定禁用，
		//替代恒值推断口径——设计稿与截图中的曲线 Y 列灰即此口径）：
		//plot3dType==1（三维曲线，节点 series.plot3dType）→ Y 轴列固定整列
		//禁用（首行 ◄► 与 ∩/U 组一并灰）；其余类型（0 瀑布/2 曲面/3 柱状）
		//与其余列（极值/X轴）维持恒值兜底判定（coordinateVaries）。
		//拍板⑥勘误（T58-6 20261119）：T58-5 曾按误拍板把网格类门控坐标互换
		//[ColX 按 y 变化/ColY 按 x 变化判定]，本笔撤销恢复"每列管各坐标"原
		//口径（各列按本列作用坐标判恒值——单列网格 cols=1 x 恒值时 X 轴列
		//灰、Y 轴列可用=原口径观感），留痕
		static bool columnEnabled(int plot3dType, int column,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs);

		//导出表格 CSV 文本装配（T47-4 20261117 用户拍板口径）：表头行
		//"横坐标,纵坐标,高度"+数据行=全部点按下标序（坐标数据表行序——网格
		//类行主序摊平同序），三列横坐标/纵坐标/高度（'f',4 与表格显示一致；
		//**无序号列**）；非有限值导空串（对齐定义曲线弹窗数值表非有限行空串
		//口径）；逗号分隔+CRLF 行尾。BOM 不在此装配——写文件侧统一
		//QTextStream UTF-8 BOM 落盘（页面 writeTableCsv 同款，二进制模式写
		//规避 Text 模式 \n 再翻译叠加 \r\r\n，mDynStiffnessMapping 先例）。
		//R58 语义不变（读数轴刻度换算=R58 第 4 项在页面/视图侧换算后入参，
		//核心保持纯数学不含轴概念——见需求文档范围划分）
		static QString exportTableCsv(const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs);

	private:
		mPointSeekCore() = delete;   //静态工具类，不可实例化（mCurveExpressionEvaluator 同款）

		//指定列第 i 点的作用坐标（越界返回 NaN；column 越界按 ColValue 兜底）
		static double coordinateAt(int column, int i, const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs);

		//有效点下标升序表（NaN 断口点不入序；曲线类型 X 列步进序与非网格
		//退化步进兜底共用——T47-3/R58；原 seekOrder 全点序消费已随 T58-5
		//拍板⑥退役删除）
		static QVector<int> validIndexOrder(const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs);

		//【新增 R58】网格形状判定：rows/cols 均正且 rows*cols==点数 → 网格
		//模式（数据=行主序摊平）；否则单行序列（rows=1/cols=N 归一语义）
		static bool isGridShape(int rows, int cols, int n);

		//【新增 R58】Z 值峰/谷单点判定：候选点恒为有效点；prevIdx/nextIdx=
		//摊平邻点下标（-1=该侧不存在：行/列边界或序列端点——端点单侧）；
		//邻点 z 非 finite=该侧不存在（既有 NaN 断口口径）；peak=true 严格
		//大于现存邻点（平台值不判峰），false=严格小于镜像
		static bool zPeakValleyAt(int i, int prevIdx, int nextIdx, bool peak,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs);

		//【新增 R58】单行内 Z 值峰/谷下标表（row 行 0..rows-1，同行左右邻
		//判定，按列序升序）——行内峰谷与 nearestValueExtremum DirX 行内
		//搜索及单行序列 DirX 整条判定共用（T58-4：原经 valueExtremumIndices
		//Rowwise(1,n,…) 中转的单行调用点改直调本助手 InRow(0,n,…) 等价改写，
		//Rowwise 随极值点集退役删除）
		static QVector<int> valueExtremumIndicesInRow(int row, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs, bool peak);

		//【新增 R58】单列内 Z 值峰/谷下标表（col 列 0..cols-1，同列上下邻
		//判定，按行序升序）——nearestValueExtremum DirY 列内搜索共用
		static QVector<int> valueExtremumIndicesInCol(int col, int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs, bool peak);

		//【新增 R58】全部列的列内 Z 值峰/谷（非网格形状=单行序列无 Y 方向，
		//返回空表；nearestValueExtremum DirY 候选源）
		static QVector<int> valueExtremumIndicesColwise(int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs, bool peak);

		//【新增 R58】序内前后一步（步进共用）：序空=-1；fromIndex 不在序内=
		//dir>0 落序首/dir<0 落序尾；越端止步不环绕（原位不动）——stepSeek
		//曲线类型 X 列/单行退化兜底口径
		static int stepInOrder(const QVector<int>& order, int fromIndex, int dir);

		//【新增 R58】升序候选表内沿 dir 最近者（严格大于/小于 fromIndex；
		//无=-1 原地不动）——nearestValueExtremum 行/列内搜索共用
		static int nearestAfterBefore(const QVector<int>& candidates,
			int fromIndex, int dir);
	};
}
