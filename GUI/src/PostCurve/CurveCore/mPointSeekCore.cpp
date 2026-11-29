#include "mPointSeekCore.h"

//QT
#include <QVector>
//STD
#include <algorithm>
#include <cmath>
#include <limits>

namespace PostCurve
{
	int mPointSeekCore::pointCount(const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs)
	{
		//三列等长口径的最小值：任一列缺失按最短列计（调用方模型数据三列恒
		//等长，此处防御不齐数据不越界）
		return qMin(xs.size(), qMin(ys.size(), zs.size()));
	}

	bool mPointSeekCore::isValidPoint(int i, const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs)
	{
		//下标有效且三坐标均 finite（NaN/±inf 任一即 NaN 断口点，不可寻——
		//对齐 R40/修订四非有限值口径）
		if (i < 0 || i >= pointCount(xs, ys, zs))
			return false;
		return qIsFinite(xs.at(i)) && qIsFinite(ys.at(i)) && qIsFinite(zs.at(i));
	}

	double mPointSeekCore::coordinateAt(int column, int i, const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs)
	{
		if (i < 0 || i >= pointCount(xs, ys, zs))
			return std::numeric_limits<double>::quiet_NaN();
		switch (column)
		{
		case ColX:
			return xs.at(i);
		case ColY:
			return ys.at(i);
		case ColValue:
		default:   //column 越界按极值列兜底（防御）
			return zs.at(i);
		}
	}

	QVector<int> mPointSeekCore::validIndexOrder(const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs)
	{
		//有效点下标升序表（NaN 断口点不入序——步进不可停驻）；曲线类型 X 列
		//步进序与非网格退化步进兜底共用（T47-3/R58；原 seekOrder 全点序消费
		//已随 T58-5 拍板⑥退役删除，勘误 T58-6 不恢复）
		QVector<int> order;
		const int n = pointCount(xs, ys, zs);
		order.reserve(n);
		for (int i = 0; i < n; ++i)
		{
			if (isValidPoint(i, xs, ys, zs))
				order.append(i);
		}
		return order;
	}

	//【T58-5 退役留痕】seekOrder(column,xs,ys,zs) 已随 20261119 拍板⑥同笔
	//删除（原实现=有效点下标集合、X/Y 列该坐标升序 std::stable_sort 等值保
	//原下标序/极值列=下标序——grep 全仓+套件复核零消费方，见头注释退役段；
	//坐标数据表行序=页面 refreshTable 直接下标序装配不受影响）。拍板⑥勘误
	//（T58-6）只撤互换、不涉本 API——退役维持不恢复

	int mPointSeekCore::globalMaxIndex(int column, const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs)
	{
		//该坐标在有效点中的最大点（并列取首个=下标最小；NaN 断口点不入候选
		//——落点必须可寻/可渲染）
		const int n = pointCount(xs, ys, zs);
		int best = -1;
		double bestV = 0.0;
		for (int i = 0; i < n; ++i)
		{
			if (!isValidPoint(i, xs, ys, zs))
				continue;
			const double v = coordinateAt(column, i, xs, ys, zs);
			if (best < 0 || v > bestV)
			{
				best = i;
				bestV = v;
			}
		}
		return best;
	}

	int mPointSeekCore::globalMinIndex(int column, const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs)
	{
		//同 globalMaxIndex 口径取最小
		const int n = pointCount(xs, ys, zs);
		int best = -1;
		double bestV = 0.0;
		for (int i = 0; i < n; ++i)
		{
			if (!isValidPoint(i, xs, ys, zs))
				continue;
			const double v = coordinateAt(column, i, xs, ys, zs);
			if (best < 0 || v < bestV)
			{
				best = i;
				bestV = v;
			}
		}
		return best;
	}

	int mPointSeekCore::globalExtremumToggle(const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs,
		int fromIndex, int dir)
	{
		//极值列首行 ◄► 全局最大/最小切换（T58-4 20261119 用户拍板⑤，替代
		//T47-2 极值点集切换口径——extremumPointSet/stepSeek 极值分支随拍板
		//退役删除）：组合既有 globalMaxIndex/globalMinIndex（ColValue，并列
		//取下标最小、NaN 断口点不入候选），不引入新扫描。►=当前在全局最大
		//→全局最小，否则→全局最大；◄=当前在全局最小→全局最大，否则→全局
		//最小；fromIndex 无效/未寻点=方向入口（►落全局最大/◄落全局最小）；
		//恒值列（最大==最小同点）防御落并列取首的极值点（单有效值即该点，
		//页面恒值列整列灰不可达——防御只证确定性）；无有效点（两 API 均 -1）
		//返回 -1
		const int maxIdx = globalMaxIndex(ColValue, xs, ys, zs);
		const int minIdx = globalMinIndex(ColValue, xs, ys, zs);
		if (maxIdx < 0 || minIdx < 0)
			return -1;   //无有效点可寻（空数据/全 NaN）
		if (dir >= 0)
			return (fromIndex == maxIdx) ? minIdx : maxIdx;
		return (fromIndex == minIdx) ? maxIdx : minIdx;
	}

	// ==================== R58 新增：网格感知 Z 值峰谷与步进 ====================
	//（R58/T58-2 收尾：退役旧 API localPeakIndices/localValleyIndices/4 参
	//extremumPointSet/7 参 stepSeek/nearestExtremum 的旧实现已随页面切换
	//新 API 同笔删除——坐标自身峰谷与坐标升序步进序语义一并退役，见头注释。
	//T58-4 二次收尾：R58 五参 extremumPointSet/valueExtremumIndicesRowwise/
	//stepSeek 极值列分支已随"极值列 ◄► 改全局最大/最小切换"拍板（20261119
	//交付后拍板⑤）同笔退役删除，消费方页面极值列改调 globalExtremumToggle。
	//T58-5 三次收尾：拍板⑥两列互换——stepSeek 网格分支 X/Y 两列对调+搜索
	//无效落点列/行结构首尾对应互换+columnEnabled 网格类门控坐标互换；
	//seekOrder 零消费方同笔退役删除，见头注释退役段。T58-6 四次收尾（20261119
	//拍板⑥勘误，用户复述互换系误拍板）：撤销上述三处互换恢复原口径
	//[stepSeek 网格分支回到 ColX=本行内 ±1/ColY=本列内 ±cols、无效落点行/列
	//结构首尾对应复位、门控回 ColX 按 x 变化/ColY 按 y 变化]，seekOrder 退役
	//维持不恢复）

	bool mPointSeekCore::isGridShape(int rows, int cols, int n)
	{
		//网格判据（R58 20261119 拍板）：rows/cols 均正且 rows*cols==点数 →
		//网格模式（数据=行主序摊平 i=行*cols+列）；否则退化为单行序列
		//（rows=1/cols=N 归一语义——曲线类型天然 rows=cols=0 即此；非网格
		//退化数据按数据索引序兜底）
		return rows > 0 && cols > 0 && rows * cols == n;
	}

	bool mPointSeekCore::zPeakValleyAt(int i, int prevIdx, int nextIdx, bool peak,
		const QVector<double>& xs, const QVector<double>& ys, const QVector<double>& zs)
	{
		//Z 值峰/谷单点判定（R58）：候选点恒为有效点（NaN 断口点不判峰谷）；
		//prevIdx/nextIdx=-1 即该侧不存在（行/列边界=断口，端点单侧）；邻点
		//z 非 finite=该侧不存在（既有 NaN 断口口径）；严格大于/小于现存邻点
		//（平台值不判峰）
		if (!isValidPoint(i, xs, ys, zs))
			return false;
		const double v = zs.at(i);
		if (prevIdx >= 0)
		{
			const double pv = zs.at(prevIdx);
			if (qIsFinite(pv) && (peak ? !(v > pv) : !(v < pv)))
				return false;
		}
		if (nextIdx >= 0)
		{
			const double nv = zs.at(nextIdx);
			if (qIsFinite(nv) && (peak ? !(v > nv) : !(v < nv)))
				return false;
		}
		return true;
	}

	QVector<int> mPointSeekCore::valueExtremumIndicesInRow(int row, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs, bool peak)
	{
		//单行内 Z 值峰/谷（R58）：同行左右邻（c±1）判定，行边界=该侧不存在
		//（端点单侧）；按列序升序产出
		QVector<int> indices;
		const int base = row * cols;
		for (int c = 0; c < cols; ++c)
		{
			const int i = base + c;
			const int prevIdx = (c > 0) ? i - 1 : -1;            //行左界=该侧不存在
			const int nextIdx = (c + 1 < cols) ? i + 1 : -1;     //行右界=该侧不存在
			if (zPeakValleyAt(i, prevIdx, nextIdx, peak, xs, ys, zs))
				indices.append(i);
		}
		return indices;
	}

	QVector<int> mPointSeekCore::valueExtremumIndicesInCol(int col, int rows, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs, bool peak)
	{
		//单列内 Z 值峰/谷（R58）：同列上下邻（r±1 同列）判定，列边界=该侧
		//不存在（端点单侧）；按行序升序产出
		QVector<int> indices;
		for (int r = 0; r < rows; ++r)
		{
			const int i = r * cols + col;
			const int prevIdx = (r > 0) ? i - cols : -1;         //列上界=该侧不存在
			const int nextIdx = (r + 1 < rows) ? i + cols : -1;  //列下界=该侧不存在
			if (zPeakValleyAt(i, prevIdx, nextIdx, peak, xs, ys, zs))
				indices.append(i);
		}
		return indices;
	}

	QVector<int> mPointSeekCore::valueExtremumIndicesColwise(int rows, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs, bool peak)
	{
		//全部列的列内 Z 值峰/谷（R58）：非网格形状=单行序列**无 Y 方向**
		//（每点上下邻恒不存在，不产出候选——调用方恒得空/-1）；列升序拼接=
		//整体下标升序
		const int n = pointCount(xs, ys, zs);
		if (!isGridShape(rows, cols, n))
			return QVector<int>();
		QVector<int> indices;
		for (int c = 0; c < cols; ++c)
			indices += valueExtremumIndicesInCol(c, rows, cols, xs, ys, zs, peak);
		return indices;
	}

	int mPointSeekCore::stepInOrder(const QVector<int>& order, int fromIndex, int dir)
	{
		//序内前后一步（步进共用口径）：序空=无点可寻 -1；fromIndex 不在序内
		//（未寻点/NaN 断口）=dir>0 落序首/dir<0 落序尾；越端止步不环绕
		//（原位不动）
		if (order.isEmpty())
			return -1;
		const int pos = order.indexOf(fromIndex);
		if (pos < 0)
			return dir >= 0 ? order.first() : order.last();
		const int next = pos + (dir >= 0 ? 1 : -1);
		if (next < 0 || next >= order.size())
			return fromIndex;
		return order.at(next);
	}

	int mPointSeekCore::stepSeek(int plot3dType, int rows, int cols, int column,
		const QVector<double>& xs, const QVector<double>& ys, const QVector<double>& zs,
		int fromIndex, int dir)
	{
		//首行 ◄► 步进（R58 网格感知，20261119 用户四项拍板：网格类 X 列=行
		//内沿 X 逐点/Y 列=列内沿 Y 逐点，峰谷=行内 Z 判定；T47-1 坐标升序
		//稳定排序步进序退役；T47-3 曲线类型 X 列按序号不变。极值列 T58-4 起
		//退出本函数——首行 ◄► 改 globalExtremumToggle 单一实现，消费方页面
		//不再有本函数极值列调用；column 非本两列[越界/极值列]防御按 Y 列
		//口径兜底。拍板⑥勘误（20261119 用户复述，T58-6）：T58-5 曾按拍板⑥
		//把网格分支两列互换，系误拍板——本笔撤销恢复原口径[ColX=本行内
		//±1/ColY=本列内 ±cols]，与 fb909336f 行为等价，留痕）
		const int n = pointCount(xs, ys, zs);
		const bool grid = isGridShape(rows, cols, n);
		if (column == ColY && plot3dType == 1)
			return -1;   //曲线类型 Y 列整列禁用（T47-2 口径；页面不可达，防御 -1）
		if (column == ColX && plot3dType == 1)
		{
			//曲线类型 X 列=有效点下标升序（T47-3 20261117 拍板不变，与
			//rows/cols 无关；跳过 NaN 断口点，无效下标落序首/尾，越端止步）
			return stepInOrder(validIndexOrder(xs, ys, zs), fromIndex, dir);
		}
		if (!grid)
		{
			//非网格退化数据（rows*cols≠点数）按数据索引序兜底（R58 20261119
			//拍板"非网格退化数据按数据索引序"；T47-1 坐标升序稳定排序步进序
			//退役，不再有任何调用方）
			return stepInOrder(validIndexOrder(xs, ys, zs), fromIndex, dir);
		}
		if (column == ColX)
		{
			//网格 X 列=本行内 ±1 步进（Y 固定，对齐 HG §3.1 行内逐点——原
			//口径，拍板⑥勘误恢复）：跳过非有限（NaN 断口不停驻）、行界止步
			//不环绕
			if (!isValidPoint(fromIndex, xs, ys, zs))
			{
				//无效落点：dir>0=结构首（第 0 行首个有效点起按行主序结构序
				//顺延=首个有效点）、dir<0=结构尾；全网格无有效点=无点可寻
				const QVector<int> order = validIndexOrder(xs, ys, zs);
				if (order.isEmpty())
					return -1;
				return dir >= 0 ? order.first() : order.last();
			}
			const int row = fromIndex / cols;
			if (dir >= 0)
			{
				for (int c = fromIndex % cols + 1; c < cols; ++c)
				{
					const int i = row * cols + c;
					if (isValidPoint(i, xs, ys, zs))
						return i;
				}
				return fromIndex;   //行界止步不环绕（不跨行）
			}
			for (int c = fromIndex % cols - 1; c >= 0; --c)
			{
				const int i = row * cols + c;
				if (isValidPoint(i, xs, ys, zs))
					return i;
			}
			return fromIndex;   //行界止步不环绕
		}
		//网格 Y 列=本列内 ±cols 步进（X 固定——原口径，拍板⑥勘误恢复）：跳过
		//非有限、列界止步不环绕；column 非本两列（越界/极值列退役[T58-4]）
		//防御按 Y 列口径
		if (!isValidPoint(fromIndex, xs, ys, zs))
		{
			//无效落点：dir>0=第 0 列首个有效点（列 0 无有效点按列主序结构序
			//顺延）、dir<0=最后一列末个有效点（逆序顺延）；全网格无有效点
			//=无点可寻 -1
			if (dir >= 0)
			{
				for (int c = 0; c < cols; ++c)
				{
					for (int r = 0; r < rows; ++r)
					{
						const int i = r * cols + c;
						if (isValidPoint(i, xs, ys, zs))
							return i;
					}
				}
				return -1;
			}
			for (int c = cols - 1; c >= 0; --c)
			{
				for (int r = rows - 1; r >= 0; --r)
				{
					const int i = r * cols + c;
					if (isValidPoint(i, xs, ys, zs))
						return i;
				}
			}
			return -1;
		}
		const int col = fromIndex % cols;
		if (dir >= 0)
		{
			for (int r = fromIndex / cols + 1; r < rows; ++r)
			{
				const int i = r * cols + col;
				if (isValidPoint(i, xs, ys, zs))
					return i;
			}
			return fromIndex;   //列界止步不环绕（不跨列）
		}
		for (int r = fromIndex / cols - 1; r >= 0; --r)
		{
			const int i = r * cols + col;
			if (isValidPoint(i, xs, ys, zs))
				return i;
		}
		return fromIndex;   //列界止步不环绕
	}

	int mPointSeekCore::nearestAfterBefore(const QVector<int>& candidates,
		int fromIndex, int dir)
	{
		//升序候选表内沿 dir 最近者（严格大于/小于 fromIndex——当前点自身为
		//峰/谷时取下一个；方向无后继=-1 原地不动不环绕）
		if (dir >= 0)
		{
			for (int e : candidates)
			{
				if (e > fromIndex)
					return e;
			}
			return -1;
		}
		for (int k = candidates.size() - 1; k >= 0; --k)
		{
			const int e = candidates.at(k);
			if (e < fromIndex)
				return e;
		}
		return -1;
	}

	int mPointSeekCore::nearestValueExtremum(int rows, int cols, int direction,
		const QVector<double>& xs, const QVector<double>& ys, const QVector<double>& zs,
		int fromIndex, bool peak, int dir)
	{
		//◄∩/►∩/◄U/►U（R58 新口径，20261119 用户拍板推翻 T47-3 坐标自身峰谷，
		//对齐 HG §3.3 局部极值=数值的峰谷）：Z 值按方向、行/列内——当前点
		//所在行/列内沿 dir 搜索最近候选；不跨行/列（耗尽 -1 原地不动）；
		//fromIndex 无效落结构首/尾候选（详见头注释）
		const int n = pointCount(xs, ys, zs);
		if (direction != DirX && direction != DirY)
			return -1;   //方向越界防御
		const bool grid = isGridShape(rows, cols, n);
		if (direction == DirX)
		{
			if (!grid)
			{
				//单行序列：X 方向=整条序列（曲线类型既有行为兼容；无效落点
				//=第 0 行[唯一行]首个/末个候选。T58-4：原经 valueExtremum
				//IndicesRowwise(1,n,…) 中转与直调 InRow(0,n,…) 等价[rows=1
				//归一后同为第 0 行单次行内判定]——Rowwise 随极值点集退役
				//删除后改直调）
				const QVector<int> cand = valueExtremumIndicesInRow(0, n, xs, ys, zs, peak);
				if (!isValidPoint(fromIndex, xs, ys, zs))
					return cand.isEmpty() ? -1 : (dir >= 0 ? cand.first() : cand.last());
				return nearestAfterBefore(cand, fromIndex, dir);
			}
			if (!isValidPoint(fromIndex, xs, ys, zs))
			{
				//无效落点：dir>0=第 0 行首个候选（行 0 无候选按行序结构顺延）、
				//dir<0=最后一行末个候选（逆行序顺延）；全网格无候选=-1
				if (dir >= 0)
				{
					for (int r = 0; r < rows; ++r)
					{
						const QVector<int> cand = valueExtremumIndicesInRow(r, cols, xs, ys, zs, peak);
						if (!cand.isEmpty())
							return cand.first();
					}
					return -1;
				}
				for (int r = rows - 1; r >= 0; --r)
				{
					const QVector<int> cand = valueExtremumIndicesInRow(r, cols, xs, ys, zs, peak);
					if (!cand.isEmpty())
						return cand.last();
				}
				return -1;
			}
			//本行内沿 dir 最近候选（按行内序；不跨行——本行该方向无候选
			//返回 -1 原地不动）
			const int row = fromIndex / cols;
			return nearestAfterBefore(
				valueExtremumIndicesInRow(row, cols, xs, ys, zs, peak), fromIndex, dir);
		}
		//DirY 镜像（列内；单行序列无 Y 方向恒 -1——曲线类型 rows=cols=0 即此）
		if (!grid)
			return -1;
		if (!isValidPoint(fromIndex, xs, ys, zs))
		{
			//无效落点：dir>0=第 0 列首个候选（列 0 无候选按列序结构顺延）、
			//dir<0=最后一列末个候选（逆列序顺延）
			if (dir >= 0)
			{
				for (int c = 0; c < cols; ++c)
				{
					const QVector<int> cand = valueExtremumIndicesInCol(c, rows, cols, xs, ys, zs, peak);
					if (!cand.isEmpty())
						return cand.first();
				}
				return -1;
			}
			for (int c = cols - 1; c >= 0; --c)
			{
				const QVector<int> cand = valueExtremumIndicesInCol(c, rows, cols, xs, ys, zs, peak);
				if (!cand.isEmpty())
					return cand.last();
			}
			return -1;
		}
		//本列内沿 dir 最近候选（按列内序；不跨列）
		const int col = fromIndex % cols;
		return nearestAfterBefore(
			valueExtremumIndicesInCol(col, rows, cols, xs, ys, zs, peak), fromIndex, dir);
	}

	// ==================== R58 新增段结束 ====================

	bool mPointSeekCore::coordinateVaries(int column, const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs)
	{
		//列可用性：点数<2 → false；该坐标全部 finite 值不足两个或极差==0
		//（全程恒值，如用户截图曲线 y=-0.8 恒值 → Y 列整列灰）→ false
		const int n = pointCount(xs, ys, zs);
		if (n < 2)
			return false;
		double lo = 0.0, hi = 0.0;
		bool any = false;
		for (int i = 0; i < n; ++i)
		{
			const double v = coordinateAt(column, i, xs, ys, zs);
			if (!qIsFinite(v))
				continue;
			if (!any)
			{
				any = true;
				lo = hi = v;
				continue;
			}
			lo = qMin(lo, v);
			hi = qMax(hi, v);
		}
		if (!any)
			return false;
		//恒值判定=极差恰为 0（double 直接比较：全部相等值极差恒精确 0，
		//无需容差）
		return (hi - lo) != 0.0;
	}

	bool mPointSeekCore::columnEnabled(int plot3dType, int column,
		const QVector<double>& xs, const QVector<double>& ys, const QVector<double>& zs)
	{
		//三列启停统一口径（20261117 用户拍板：曲线类型 Y 列固定禁用，替代
		//恒值推断口径——设计稿与截图中的曲线 Y 列灰即此口径）：plot3dType==1
		//（三维曲线）→ Y 轴列固定整列禁用（首行 ◄► 与 ∩/U 组一并灰，即便
		//该列数值全程变化）；plot3dType 0/2/3（瀑布/曲面/柱状）与其余列
		//（极值/X轴）维持恒值兜底判定。拍板⑥勘误（T58-6 20261119）：T58-5
		//曾按误拍板把网格类门控坐标互换[网格类 ColX 传 ColY 判 y/ColY 传
		//ColX 判 x]，本笔撤销恢复本条原口径（各列按本列作用坐标判恒值，
		//单列网格 cols=1 x 恒值时 X 轴列灰/Y 轴列可用），留痕
		if (plot3dType == 1 && column == ColY)
			return false;
		return coordinateVaries(column, xs, ys, zs);
	}

	QString mPointSeekCore::exportTableCsv(const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs)
	{
		//导出表格 CSV 文本装配（T47-4 20261117 用户拍板）：表头行+全部点按
		//下标序（坐标数据表行序——refreshTable 同款最短列防御），三列 'f',4
		//（与表格显示一致；无序号列）；非有限值导空串（定义曲线弹窗数值表
		//非有限行空串口径）；逗号分隔+CRLF 行尾（CSV 惯例/mDynStiffnessMapping
		//先例同款换行）；BOM 由写文件侧统一加（见头注释）。R58 语义不变
		//（轴刻度换算口径=R58 第 4 项在页面/视图侧换算后展示）
		QString csv = QStringLiteral("横坐标,纵坐标,高度\r\n");
		const int n = pointCount(xs, ys, zs);
		for (int i = 0; i < n; ++i)
		{
			const double x = xs.at(i), y = ys.at(i), z = zs.at(i);
			csv += QStringLiteral("%1,%2,%3\r\n")
				.arg(qIsFinite(x) ? QString::number(x, 'f', 4) : QString(),
					qIsFinite(y) ? QString::number(y, 'f', 4) : QString(),
					qIsFinite(z) ? QString::number(z, 'f', 4) : QString());
		}
		return csv;
	}
}
