#include "mDatumSectionCore.h"
#include "mSectionQueryCore.h"   //R60 网格切片复用：isUsableGrid/columnRepresentativeX/assembleSlice

//QT
#include <QVector>
//STD
#include <algorithm>
#include <cmath>
#include <limits>

namespace PostCurve
{
	void mDatumSectionCore::intersectCurvePlane(const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs,
		int normalAxis, double pos,
		QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ)
	{
		outX.clear();
		outY.clear();
		outZ.clear();
		//防御：非法法向轴（仅 0=X/1=Y/2=Z）/平面位置非有限 → 空输出
		if (normalAxis != 0 && normalAxis != 1 && normalAxis != 2)
			return;
		if (!qIsFinite(pos))
			return;
		//三列不齐按最短列计（pointCount 最短防御口径）；点数<2 无相邻点对
		//→ 空输出（单点曲线无交点概念）
		const int n = qMin(xs.size(), qMin(ys.size(), zs.size()));
		if (n < 2)
			return;
		//法向分量数组按下标分流（口径=对曲线顶点取法向轴对应坐标判交）
		const QVector<double>& nrm = (normalAxis == 0) ? xs
			: (normalAxis == 1) ? ys : zs;
		//交点产出（含去重）：相邻三坐标分量全等（==精确比较）者只保留首个
		//——端点恰在平面上的共享段（前段终点规则+后段起点规则产出同一顶点）
		auto emitHit = [&](double hx, double hy, double hz)
		{
			if (!outX.isEmpty() && outX.last() == hx
				&& outY.last() == hy && outZ.last() == hz)
				return;   //去重口径：相邻全等不重复输出
			outX.append(hx);
			outY.append(hy);
			outZ.append(hz);
		};
		//逐相邻点对求交（自洽口径见文件头：起点/终点/穿越三规则；相切同号
		//不产点；段任一端点任一分量非有限整段跳过——qIsFinite 口径
		//mSectionQueryCore 同款，断口邻域不产点）
		for (int i = 0; i + 1 < n; ++i)
		{
			if (!qIsFinite(xs.at(i)) || !qIsFinite(ys.at(i)) || !qIsFinite(zs.at(i))
				|| !qIsFinite(xs.at(i + 1)) || !qIsFinite(ys.at(i + 1))
				|| !qIsFinite(zs.at(i + 1)))
				continue;   //非有限断口段跳过
			const double d1 = nrm.at(i) - pos;
			const double d2 = nrm.at(i + 1) - pos;
			if (d1 == 0.0)
			{
				//起点规则：段起点恰在平面上 → p1 计为交点
				emitHit(xs.at(i), ys.at(i), zs.at(i));
			}
			if (d2 == 0.0 && d1 != 0.0)
			{
				//终点规则：段终点恰在平面上 → p2 计为交点（末顶点无后段
				//触发由前段产出；段间共享顶点双计，交给 emitHit 去重）
				emitHit(xs.at(i + 1), ys.at(i + 1), zs.at(i + 1));
			}
			else if (d1 != 0.0 && d2 != 0.0 && d1 * d2 < 0.0)
			{
				//穿越规则：t=d1/(d1-d2)∈(0,1)，交点三坐标全部线性插值
				//（不取整不清洗；相切 d1*d2>=0 不产点）
				const double t = d1 / (d1 - d2);
				emitHit(xs.at(i) + (xs.at(i + 1) - xs.at(i)) * t,
					ys.at(i) + (ys.at(i + 1) - ys.at(i)) * t,
					zs.at(i) + (zs.at(i + 1) - zs.at(i)) * t);
			}
		}
	}

	bool mDatumSectionCore::assembleGridSlice(int plot3dType, int normalAxis,
		double pos, int rows, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs,
		QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ,
		QString* errMsg)
	{
		outX.clear();
		outY.clear();
		outZ.clear();
		QString err;
		//网格有效性复用 mSectionQueryCore::isUsableGrid（plot3dType 0/2/3 且
		//rows*cols==点数三列最短防御）——曲线类型 1/条带退化/脏维度恒 false
		if (!mSectionQueryCore::isUsableGrid(plot3dType, rows, cols, xs, ys, zs))
			err = QStringLiteral("网格数据无效，无法解析基准面切片");
		else if (normalAxis == 2)
			err = QStringLiteral("暂不支持法向 Z 的网格切片");   //T60-2 警告框口径
		else if (normalAxis != 0 && normalAxis != 1)
			err = QStringLiteral("非法法向轴，仅支持 X/Y/Z（0/1/2）");
		else if (!qIsFinite(pos))
			err = QStringLiteral("平面位置非有限，无法解析切片");
		if (!err.isEmpty())
		{
			if (errMsg)
				*errMsg = err;
			return false;
		}
		if (normalAxis == 0)
		{
			//法向 X：逐列代表值（该列全部有限点 X 均值，复用 mSectionQueryCore::
			//columnRepresentativeX——public 同源口径）取最近列（最近者胜无容差，
			//并列取列下标小；全 NaN 列不参与）
			QVector<double> colReps;
			colReps.reserve(cols);
			for (int c = 0; c < cols; ++c)
				colReps.append(mSectionQueryCore::columnRepresentativeX(
					rows, cols, xs, ys, zs, c));
			const int col = nearestRepIndex(colReps, pos);
			if (col < 0)
			{
				if (errMsg)
					*errMsg = QStringLiteral("网格无可用列（列代表值全非有限）");
				return false;
			}
			//切片装配复用 mSectionQueryCore::assembleSlice（该列依行下标序，
			//保留非有限断口原值，坐标取各点实值不插值不清洗）；R61 拍板：装配
			//后末段统一接贪心最近邻链（法向轴 0）——切片点共享法向坐标 X，
			//链退化按 Y 最近排序（规则网格行序=Y 升序时与 R60 行序一致）
			QVector<double> sliceX, sliceY, sliceZ;
			mSectionQueryCore::assembleSlice(rows, cols, xs, ys, zs, col,
				sliceX, sliceY, sliceZ);
			chainPointsByNearestY(sliceX, sliceY, sliceZ, 0,
				outX, outY, outZ);
			return true;
		}
		//法向 Y：行镜像——自实现同口径行代表值（mSectionQueryCore::
		//rowRepresentativeY 为 private 不改既有文件）+最近行解析+按列下标序
		//装配该行三数组（保留非有限断口原值）；R61 拍板：装配后末段接贪心链
		//(法向轴 1，同上口径——链退化按 X 最近排序，与 R60 列序一致性同款)
		QVector<double> rowReps;
		rowReps.reserve(rows);
		for (int r = 0; r < rows; ++r)
			rowReps.append(rowRepresentativeYOf(rows, cols, ys, r));
		const int row = nearestRepIndex(rowReps, pos);
		if (row < 0)
		{
			if (errMsg)
				*errMsg = QStringLiteral("网格无可用行（行代表值全非有限）");
			return false;
		}
		QVector<double> sliceX, sliceY, sliceZ;
		sliceX.reserve(cols);
		sliceY.reserve(cols);
		sliceZ.reserve(cols);
		for (int c = 0; c < cols; ++c)
		{
			const int i = row * cols + c;
			sliceX.append(xs.at(i));
			sliceY.append(ys.at(i));
			sliceZ.append(zs.at(i));
		}
		chainPointsByNearestY(sliceX, sliceY, sliceZ, 1, outX, outY, outZ);
		return true;
	}

	double mDatumSectionCore::rowRepresentativeYOf(int rows, int cols,
		const QVector<double>& ys, int row)
	{
		//行代表值=该行全部有限点 Y 均值（口径与 mSectionQueryCore::
		//rowRepresentativeY 同源勿双头维护——非有限点不入统计/行内无有限点
		//=NaN 不达标；张量网格口径 ys[row*cols+c] 逐列统计，同行 Y 值按装配
		//口径恒等）
		if (row < 0 || row >= rows)
			return std::numeric_limits<double>::quiet_NaN();
		double sum = 0.0;
		int n = 0;
		for (int c = 0; c < cols; ++c)
		{
			const double y = ys.at(row * cols + c);
			if (!qIsFinite(y))
				continue;   //非有限点不入统计
			sum += y;
			++n;
		}
		if (n <= 0)
			return std::numeric_limits<double>::quiet_NaN();
		return sum / static_cast<double>(n);
	}

	int mDatumSectionCore::nearestRepIndex(const QVector<double>& reps, double pos)
	{
		//最近者胜无容差（R55 路径最近邻口径）：代表值与 pos 差绝对值最小者，
		//并列取下标小者（严格小于才替换=首个达标最小差保留）；代表值非有限
		//（全 NaN 列/行）不参与；pos 非有限或全非有限 → -1
		if (!qIsFinite(pos))
			return -1;
		int best = -1;
		double bestDiff = 0.0;
		for (int i = 0; i < reps.size(); ++i)
		{
			const double rep = reps.at(i);
			if (!qIsFinite(rep))
				continue;
			const double diff = std::fabs(rep - pos);
			if (best < 0 || diff < bestDiff)
			{
				best = i;
				bestDiff = diff;
			}
		}
		return best;
	}

	void mDatumSectionCore::extractContourPoints(int plot3dType, int rows,
		int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs, double pos,
		QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ)
	{
		outX.clear();
		outY.clear();
		outZ.clear();
		//防御：网格有效性复用 isUsableGrid 同口径（plot3dType 0/2/3 且
		//rows*cols==点数三列最短防御）；pos（等值高度）非有限 → 空输出
		if (!mSectionQueryCore::isUsableGrid(plot3dType, rows, cols, xs, ys, zs))
			return;
		if (!qIsFinite(pos))
			return;
		//marching squares 逐 cell 提取（口径见文件头）：cell 四角按行主序取
		//下标，角位顺时针 0=(r,c)/1=(r,c+1)/2=(r+1,c+1)/3=(r+1,c)（行=+Y 向上、
		//列=+X 向右的张量网格装配口径，角位编号仅用于 case/跃迁判定，散点
		//输出与角位朝向无关）
		for (int r = 0; r + 1 < rows; ++r)
		{
			for (int c = 0; c + 1 < cols; ++c)
			{
				const int idx[4] = { r * cols + c, r * cols + c + 1,
					(r + 1) * cols + c + 1, (r + 1) * cols + c };
				const double z[4] = { zs.at(idx[0]), zs.at(idx[1]),
					zs.at(idx[2]), zs.at(idx[3]) };
				//NaN 断口：cell 任一角非有限 → 整 cell 跳过（qIsFinite 口径，
				//等值线在断口 cell 处自然断开不产点）
				if (!qIsFinite(z[0]) || !qIsFinite(z[1])
					|| !qIsFinite(z[2]) || !qIsFinite(z[3]))
					continue;
				//case 编码：位 k=角 k 满足 z>=pos（"≥平面"计高位，== 精确
				//比较口径，顶点恰在平面上计高位，行为确定）
				int caseIdx = 0;
				for (int k = 0; k < 4; ++k)
				{
					if (z[k] >= pos)
						caseIdx |= (1 << k);
				}
				//四角同侧（case 0 全低位/case 15 全高位）无等值线穿过
				if (caseIdx == 0x0 || caseIdx == 0xF)
					continue;
				if (caseIdx == 5 || caseIdx == 10)
				{
					//鞍点二义性消解（case 5/10 对角同值，口径注释留痕）：按
					//cell 中心均值与 pos 比较决定两条等值线在 cell 内的对角
					//配对（centerMean>=pos 时高角对相连、低角对相连，反之
					//交叉配对）——散点输出口径下两种配对产出的边交点集恒等
					//（四边全部跃迁各产一点），配对仅影响环拓扑聚合；R61
					//拍板不聚合环、统一交贪心链，故 centerMean 留痕不参与
					//散点输出，鞍点散点行为确定
					const double centerMean
						= 0.25 * (z[0] + z[1] + z[2] + z[3]);
					(void)centerMean;
				}
				//四边交点产出（散点直入池，共享边相邻 cell 双计不去重——
				//聚合/去重留给贪心链收敛）：两端角位跃迁（位不同）的网格边
				//上线性插值 t=(pos-za)/(zb-za)∈[0,1]，位不同蕴含 za!=zb 不
				//除零；角恰在平面上时 t 取 0/1=顶点本身；交点 (x,y) 插值、
				//z=pos（交点恒在基准面上，法向 Z 坐标=等值高度）
				for (int e = 0; e < 4; ++e)
				{
					const int a = e;
					const int b = (e + 1) & 3;   //角 a-角 b 构成边 e（环绕）
					if (((caseIdx >> a) & 1) == ((caseIdx >> b) & 1))
						continue;   //两端同侧无边交点
					const double za = z[a];
					const double zb = z[b];
					const double t = (pos - za) / (zb - za);
					const int ia = idx[a];
					const int ib = idx[b];
					outX.append(xs.at(ia) + (xs.at(ib) - xs.at(ia)) * t);
					outY.append(ys.at(ia) + (ys.at(ib) - ys.at(ia)) * t);
					outZ.append(pos);
				}
			}
		}
	}

	void mDatumSectionCore::chainPointsByNearestY(const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs,
		int normalAxis,
		QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ)
	{
		outX.clear();
		outY.clear();
		outZ.clear();
		//三列不齐按最短列计（pointCount 最短防御口径）；空直返
		const int n = qMin(xs.size(), qMin(ys.size(), zs.size()));
		if (n <= 0)
			return;
		if (n == 1)
		{
			//单点直返（防御口径：无可跳点，原序输出）
			outX.append(xs.at(0));
			outY.append(ys.at(0));
			outZ.append(zs.at(0));
			return;
		}
		const bool axisValid = (normalAxis == 0 || normalAxis == 1
			|| normalAxis == 2);
		//法向分量数组按下标分流（非法轴按全体同组处理——无法向分组语义时
		//退化为纯 Y 最近链，起点=Y 最小，防御不崩）
		const QVector<double>& nrm = (normalAxis == 0) ? xs
			: (normalAxis == 1) ? ys : zs;
		//起点选取（R61 拍板③）：与法向坐标相同的点组中 Y 最小者——同值组取
		//精确 == 组，参考值取法向分量最小值（qIsFinite 口径：非有限分量不入
		//统计；严格同值时=该公共值，与"首点值/众数"等价；非严格同值时天然
		//落到"最小法向分量者的 Y 最小点"回退口径，一规则覆盖两拍板分支）。
		//组内 Y 最小（并列比 X、再比下标，严格小于才替换）；参考值全非有限
		//（防御：理论不出现）按全体同组处理
		double refNrm = std::numeric_limits<double>::infinity();
		if (axisValid)
		{
			for (int i = 0; i < n; ++i)
			{
				const double v = nrm.at(i);
				if (qIsFinite(v) && v < refNrm)
					refNrm = v;
			}
		}
		const bool hasGroup = !axisValid
			|| qIsFinite(refNrm);   //非法轴/参考值全非有限 → 全体同组
		int start = -1;
		for (int i = 0; i < n; ++i)
		{
			if (hasGroup && axisValid && nrm.at(i) != refNrm)
				continue;   //精确 == 同值组过滤（非有限分量 != 任何有限参考值）
			if (start < 0
				|| ys.at(i) < ys.at(start)
				|| (ys.at(i) == ys.at(start) && xs.at(i) < xs.at(start)))
				start = i;   //组内 Y 最小，并列比 X（严格小于才替换=下标小者保留）
		}
		//贪心跳转：每步从当前点跳剩余点中 Y 距离最近者（|ΔY| 最小，并列比
		//|ΔX|，再并列取下标小者——严格小于才替换）。非有限分量点由比较律
		//自然殿后（|Δ| 非有限按 +inf 计：有限点先链完、非有限点收尾；全部
		//非有限时并列取下标序，确定不崩）。理论局限（拍板知悉）：稀疏散点
		//可能跨环连边（HG 图 3 锯齿观感），不做环检测修正
		const double inf = std::numeric_limits<double>::infinity();
		QVector<bool> used(n, false);
		QVector<int> order;
		order.reserve(n);
		int cur = start;
		used[cur] = true;
		order.append(cur);
		for (int step = 1; step < n; ++step)
		{
			int best = -1;
			double bestDY = 0.0;
			double bestDX = 0.0;
			for (int i = 0; i < n; ++i)
			{
				if (used.at(i))
					continue;
				//|ΔY|/|ΔX| 非有限按 +inf 计（NaN 比较律不可依赖，显式归一）
				const double dy = (qIsFinite(ys.at(i)) && qIsFinite(ys.at(cur)))
					? std::fabs(ys.at(i) - ys.at(cur)) : inf;
				const double dx = (qIsFinite(xs.at(i)) && qIsFinite(xs.at(cur)))
					? std::fabs(xs.at(i) - xs.at(cur)) : inf;
				if (best < 0 || dy < bestDY
					|| (dy == bestDY && dx < bestDX))
				{
					best = i;
					bestDY = dy;
					bestDX = dx;
				}
			}
			cur = best;
			used[cur] = true;
			order.append(cur);
		}
		//按链序输出（输出点数=输入点数，单链链完）
		outX.reserve(n);
		outY.reserve(n);
		outZ.reserve(n);
		for (int k = 0; k < n; ++k)
		{
			const int i = order.at(k);
			outX.append(xs.at(i));
			outY.append(ys.at(i));
			outZ.append(zs.at(i));
		}
	}

	void mDatumSectionCore::chainPointsByColumnScan(const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs,
		QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ)
	{
		outX.clear();
		outY.clear();
		outZ.clear();
		//三列不齐按最短列计（pointCount 最短防御口径）；空直返
		const int n = qMin(xs.size(), qMin(ys.size(), zs.size()));
		if (n <= 0)
			return;
		//单点直返（防御口径：无可排序点，原序输出）
		if (n == 1)
		{
			outX.append(xs.at(0));
			outY.append(ys.at(0));
			outZ.append(zs.at(0));
			return;
		}
		//有限键点（X、Y 均有限）稳定排序：X 升序为主键、Y 升序为次键，再并列
		//按原下标（!=/< 精确比较，-0.0 与 0.0 同键）。非有限键点不入比较——
		//NaN 不满足严格弱序会污染排序，故先分流、排序后按原下标殿后
		QVector<int> order;
		order.reserve(n);
		for (int i = 0; i < n; ++i)
		{
			if (qIsFinite(xs.at(i)) && qIsFinite(ys.at(i)))
				order.append(i);
		}
		std::stable_sort(order.begin(), order.end(),
			[&xs, &ys](int a, int b)
			{
				if (xs.at(a) != xs.at(b))
					return xs.at(a) < xs.at(b);
				return ys.at(a) < ys.at(b);
			});
		for (int i = 0; i < n; ++i)
		{
			if (!(qIsFinite(xs.at(i)) && qIsFinite(ys.at(i))))
				order.append(i);
		}
		//按序输出（输出点数=输入点数，三数组同步重排；不去重——共享边双计点
		//同键相邻，零长度段无观感影响）
		outX.reserve(n);
		outY.reserve(n);
		outZ.reserve(n);
		for (int k = 0; k < n; ++k)
		{
			const int i = order.at(k);
			outX.append(xs.at(i));
			outY.append(ys.at(i));
			outZ.append(zs.at(i));
		}
	}
}
