#include "mSectionQueryCore.h"
#include "../mCurveExpressionEvaluator.h"   //R55 方程截取：自研引擎一元求值（禁 muParser 直引）

//QT
#include <QVector>
//STD
#include <cmath>
#include <limits>

namespace PostCurve
{
	namespace
	{
		//最近格单元解析（R55 路径类装配共用局部件）：px/py 对列/行代表值
		//差绝对值最近者胜（无容差，HG 最近邻口径；并列取下标最小=严格小于
		//才替换）。代表值 NaN（该列/行无有限点）不参与；px/py 非有限或全部
		//列/行代表值 NaN → false（调用方按断口处理）
		bool nearestCell(const QVector<double>& colRep, const QVector<double>& rowRep,
			double px, double py, int& outCol, int& outRow)
		{
			outCol = -1;
			outRow = -1;
			if (!qIsFinite(px) || !qIsFinite(py))
				return false;
			int bestC = -1, bestR = -1;
			double bestCd = 0.0, bestRd = 0.0;
			for (int c = 0; c < colRep.size(); ++c)
			{
				const double rep = colRep.at(c);
				if (!qIsFinite(rep))
					continue;
				const double diff = std::fabs(rep - px);
				if (bestC < 0 || diff < bestCd)
				{
					bestC = c;
					bestCd = diff;
				}
			}
			for (int r = 0; r < rowRep.size(); ++r)
			{
				const double rep = rowRep.at(r);
				if (!qIsFinite(rep))
					continue;
				const double diff = std::fabs(rep - py);
				if (bestR < 0 || diff < bestRd)
				{
					bestR = r;
					bestRd = diff;
				}
			}
			if (bestC < 0 || bestR < 0)
				return false;
			outCol = bestC;
			outRow = bestR;
			return true;
		}
	}
	int mSectionQueryCore::pointCount(const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs)
	{
		//三列等长口径的最小值（mPointSeekCore::pointCount 同款防御）
		return qMin(xs.size(), qMin(ys.size(), zs.size()));
	}

	bool mSectionQueryCore::validGrid(int rows, int cols, const QVector<double>& xs,
		const QVector<double>& ys, const QVector<double>& zs)
	{
		//网格口径有效性：行列均正且 rows*cols==点数（张量网格装配口径
		//xs[r*cols+c]=X 轴第 c 值——mDefine3DCurveDlg 装配注释为准）。条带退化
		//rows=0 与脏数据（行列积≠点数）恒无效
		if (rows <= 0 || cols <= 0)
			return false;
		//行列积先按 long long 防溢出再比对（脏大数防御，与 rebuild
		//rows*cols!=size 的 int 直接乘不同口径——本层入参来自模型持久化值，
		//防御脏数据不越界）
		const long long total = static_cast<long long>(rows)
			* static_cast<long long>(cols);
		return total == pointCount(xs, ys, zs);
	}

	bool mSectionQueryCore::isUsableGrid(int plot3dType, int rows, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs)
	{
		//网格类曲线可用性单一判据：plot3dType 0 瀑布/2 曲面/3 柱状（曲线类型
		//1 无网格概念）且网格口径有效（isUsableGrid 调 validGrid 复用同一实现）
		if (plot3dType != 0 && plot3dType != 2 && plot3dType != 3)
			return false;
		return validGrid(rows, cols, xs, ys, zs);
	}

	double mSectionQueryCore::columnRepresentativeX(int rows, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs, int col)
	{
		//列代表值=该列全部有限点 X 均值（非有限点不入统计——NaN 断口点不参与
		//口径，mPointSeekCore 同款）；列内无有限点=NaN 不达标。张量网格口径
		//xs[r*cols+col] 逐行统计（同列 X 值按装配口径恒等，逐行均值=代表值，
		//兼容脏数据列内非恒等时的均值化口径）
		if (!validGrid(rows, cols, xs, ys, zs))
			return std::numeric_limits<double>::quiet_NaN();
		if (col < 0 || col >= cols)
			return std::numeric_limits<double>::quiet_NaN();
		double sum = 0.0;
		int n = 0;
		for (int r = 0; r < rows; ++r)
		{
			const double x = xs.at(r * cols + col);
			if (!qIsFinite(x))
				continue;   //非有限点不入统计
			sum += x;
			++n;
		}
		if (n <= 0)
			return std::numeric_limits<double>::quiet_NaN();
		return sum / static_cast<double>(n);
	}

	int mSectionQueryCore::resolveColumn(int rows, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs, double v, double tol)
	{
		//解析列：网格无效恒 -1（rows*cols≠点数或任一为 0，条带退化/脏数据
		//防御）；容差非有限或负恒 -1；截取值非有限恒 -1（无意义比较）。逐列
		//代表值取与 v 差绝对值最小且 ≤tol 者，并列取列下标最小者（严格小于
		//才替换=首个达标最小差保留）
		if (!validGrid(rows, cols, xs, ys, zs))
			return -1;
		if (!qIsFinite(v) || !qIsFinite(tol) || tol < 0.0)
			return -1;
		int best = -1;
		double bestDiff = 0.0;
		for (int c = 0; c < cols; ++c)
		{
			const double rep = columnRepresentativeX(rows, cols, xs, ys, zs, c);
			if (!qIsFinite(rep))
				continue;   //列内无有限点=NaN 代表值不达标
			const double diff = std::fabs(rep - v);
			if (diff > tol)
				continue;   //超出容差（恰等于 tol 按 ≤ 精确判定达标）
			if (best < 0 || diff < bestDiff)
			{
				best = c;
				bestDiff = diff;
			}
		}
		return best;
	}

	void mSectionQueryCore::assembleSlice(int rows, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs, int col,
		QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ)
	{
		//切片装配：按解析列依行下标序取点（张量网格口径下标 i=r*cols+col，
		//行序=该列自上而下点序=截面点序，对齐 HG 切割线）；保留全部行（非
		//有限点=断口，既有 NaN 断口渲染口径——坐标取各点实值不插值不清洗）
		outX.clear();
		outY.clear();
		outZ.clear();
		if (!validGrid(rows, cols, xs, ys, zs))
			return;   //网格无效输出空数组（防御不崩）
		if (col < 0 || col >= cols)
			return;
		outX.reserve(rows);
		outY.reserve(rows);
		outZ.reserve(rows);
		for (int r = 0; r < rows; ++r)
		{
			const int i = r * cols + col;
			outX.append(xs.at(i));
			outY.append(ys.at(i));
			outZ.append(zs.at(i));
		}
	}

	double mSectionQueryCore::rowRepresentativeY(int rows, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs, int row)
	{
		//行代表值=该行全部有限点 Y 均值（columnRepresentativeX 行维度镜像，
		//口径同款：非有限点不入统计/行内无有限点=NaN 不达标。张量网格口径
		//ys[r*cols+col] 逐列统计（同行 Y 值按装配口径恒等））
		if (!validGrid(rows, cols, xs, ys, zs))
			return std::numeric_limits<double>::quiet_NaN();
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

	//--- 路径类截取（R55） ---

	bool mSectionQueryCore::sampleEquationPath(const QString& eqX, const QString& eqY,
		QVector<double>& outPx, QVector<double>& outPy, QString& errMsg)
	{
		outPx.clear();
		outPy.clear();
		errMsg.clear();
		//表达式非空校验（引擎对空串报解析错，这里先行给出更明确口径）
		if (eqX.trimmed().isEmpty() || eqY.trimmed().isEmpty())
		{
			errMsg = QStringLiteral("X/Y 表达式为空，无法取样方程路径");
			return false;
		}
		//参数 t∈[0,1] 均匀 201 点（HG 教程口径）；变量绑定口径探查留痕
		//（T55-1 评审记录）：自研引擎一元求值唯一自由变量为 "x"（2D 数学页
		//先例；二元网格求值另有 "x"+"y"），方程参数变量沿用 "x"——t 采样
		//序列经 xSamples 喂入，X/Y 表达式写作 f(x)
		QVector<double> tSamples;
		tSamples.reserve(kEquationPathSamples);
		for (int i = 0; i < kEquationPathSamples; ++i)
			tSamples.append(static_cast<double>(i)
				/ static_cast<double>(kEquationPathSamples - 1));
		const QList<CurveRefData> noRefs;   //纯参数表达式：含曲线引用 p1w1c1.y
		                                    //由引擎报"引用向量无数据"（不开放）
		QString err;
		if (!mCurveExpressionEvaluator::evaluate(eqX, noRefs, tSamples, outPx, err))
		{
			outPx.clear();
			errMsg = QStringLiteral("X 表达式求值失败：%1").arg(err);
			return false;
		}
		if (!mCurveExpressionEvaluator::evaluate(eqY, noRefs, tSamples, outPy, err))
		{
			outPx.clear();
			outPy.clear();
			errMsg = QStringLiteral("Y 表达式求值失败：%1").arg(err);
			return false;
		}
		//等长防御（evaluate 成功即与采样等长，此处兜底脏输出）
		if (outPx.size() != kEquationPathSamples
			|| outPy.size() != kEquationPathSamples)
		{
			outPx.clear();
			outPy.clear();
			errMsg = QStringLiteral("方程取样点数异常，无法解析路径");
			return false;
		}
		return true;
	}

	bool mSectionQueryCore::assemblePathSlice(int rows, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs,
		const QVector<double>& pathX, const QVector<double>& pathY,
		QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ,
		QString& errMsg)
	{
		outX.clear();
		outY.clear();
		outZ.clear();
		errMsg.clear();
		if (!validGrid(rows, cols, xs, ys, zs))
		{
			errMsg = QStringLiteral("网格数据无效，无法解析路径切片");
			return false;
		}
		const int n = qMin(pathX.size(), pathY.size());
		if (n <= 0)
		{
			errMsg = QStringLiteral("路径点列为空，无法解析切片");
			return false;
		}
		//列/行代表值一次性预算（路径逐点最近邻 O(cols+rows)，免去逐点全网格
		//扫描；全 NaN 列/行不参与最近邻）
		QVector<double> colRep(cols), rowRep(rows);
		for (int c = 0; c < cols; ++c)
			colRep[c] = columnRepresentativeX(rows, cols, xs, ys, zs, c);
		for (int r = 0; r < rows; ++r)
			rowRep[r] = rowRepresentativeY(rows, cols, xs, ys, zs, r);
		const double kNaN = std::numeric_limits<double>::quiet_NaN();
		outX.reserve(n);
		outY.reserve(n);
		outZ.reserve(n);
		int finiteCount = 0;
		for (int i = 0; i < n; ++i)
		{
			const double px = pathX.at(i);
			const double py = pathY.at(i);
			//最近列/行 → 网格 Z（最近者胜无容差）；路径点非有限/网格断口
			//→ NaN 断口（坐标保留原值，与 assembleSlice 保留全部行同口径）
			int c = -1, r = -1;
			double z = kNaN;
			if (nearestCell(colRep, rowRep, px, py, c, r))
				z = zs.at(r * cols + c);
			if (!qIsFinite(z))
				z = kNaN;
			else
				++finiteCount;
			outX.append(px);
			outY.append(py);
			outZ.append(z);
		}
		if (finiteCount < 2)
		{
			outX.clear();
			outY.clear();
			outZ.clear();
			errMsg = QStringLiteral("方程路径与网格无有效交叠（有限取样不足 2 点）");
			return false;
		}
		return true;
	}

	bool mSectionQueryCore::assemblePointListSlice(int rows, int cols,
		const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs,
		const QVector<mSectionEntry::PathPoint>& pts,
		QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ,
		QString& errMsg)
	{
		outX.clear();
		outY.clear();
		outZ.clear();
		errMsg.clear();
		if (!validGrid(rows, cols, xs, ys, zs))
		{
			errMsg = QStringLiteral("网格数据无效，无法解析点列表切片");
			return false;
		}
		//重复点合并（与前一点 px/py 全等者跳过；NaN 恒不等自然不合并，
		//断口点不因数值相等被误删）
		QVector<mSectionEntry::PathPoint> merged;
		merged.reserve(pts.size());
		for (const mSectionEntry::PathPoint& p : pts)
		{
			if (!merged.isEmpty()
				&& merged.last().px == p.px && merged.last().py == p.py)
				continue;
			merged.append(p);
		}
		if (merged.size() < 2)
		{
			errMsg = QStringLiteral("点列表至少需要 2 个不同点才能成线");
			return false;
		}
		//列/行代表值一次性预算（assemblePathSlice 同款）
		QVector<double> colRep(cols), rowRep(rows);
		for (int c = 0; c < cols; ++c)
			colRep[c] = columnRepresentativeX(rows, cols, xs, ys, zs, c);
		for (int r = 0; r < rows; ++r)
			rowRep[r] = rowRepresentativeY(rows, cols, xs, ys, zs, r);
		const double kNaN = std::numeric_limits<double>::quiet_NaN();
		int finiteCount = 0;
		//单样本追加：z 非有限=断口（NaN 原样）；px/py 任一非有限该样本整体
		//不可用（不参与有限样本计数——渲染上该点即折线断口）
		auto appendSample = [&](double px, double py, double z)
		{
			if (!qIsFinite(z))
				z = kNaN;
			outX.append(px);
			outY.append(py);
			outZ.append(z);
			if (qIsFinite(px) && qIsFinite(py) && qIsFinite(z))
				++finiteCount;
		};
		//依序过点折线：用户点处 Z=用户输入 pz（需求拍板口径）；段间按网格
		//分辨率补采样（步数=两端点最近格行列距最大值；端点不可解析时退化为
		//直连=不补采样）取最近网格 Z
		for (int k = 0; k + 1 < merged.size(); ++k)
		{
			const mSectionEntry::PathPoint& a = merged.at(k);
			const mSectionEntry::PathPoint& b = merged.at(k + 1);
			appendSample(a.px, a.py, a.pz);
			int ca = -1, ra = -1, cb = -1, rb = -1;
			const bool aOk = nearestCell(colRep, rowRep, a.px, a.py, ca, ra);
			const bool bOk = nearestCell(colRep, rowRep, b.px, b.py, cb, rb);
			if (aOk && bOk)
			{
				const int steps = qMax(std::abs(cb - ca), std::abs(rb - ra));
				for (int j = 1; j < steps; ++j)
				{
					const double t = static_cast<double>(j) / static_cast<double>(steps);
					const double px = a.px + (b.px - a.px) * t;
					const double py = a.py + (b.py - a.py) * t;
					int c = -1, r = -1;
					double z = kNaN;
					if (nearestCell(colRep, rowRep, px, py, c, r))
						z = zs.at(r * cols + c);
					appendSample(px, py, z);
				}
			}
		}
		const mSectionEntry::PathPoint& last = merged.last();
		appendSample(last.px, last.py, last.pz);
		if (finiteCount < 2)
		{
			outX.clear();
			outY.clear();
			outZ.clear();
			errMsg = QStringLiteral("点列表路径与网格无有效交叠（有限取样不足 2 点）");
			return false;
		}
		return true;
	}

	bool mSectionQueryCore::assembleEntrySlice(const mSectionEntry& entry, int rows,
		int cols, const QVector<double>& xs, const QVector<double>& ys,
		const QVector<double>& zs,
		QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ,
		QString* errMsg)
	{
		QString err;
		bool ok = false;
		switch (entry.type)
		{
		case mSectionEntry::kEquation:
		{
			//方程截取：先取样参数路径（求值失败带引擎中文 err），再最近邻
			//解析切片
			QVector<double> px, py;
			if (sampleEquationPath(entry.eqX, entry.eqY, px, py, err))
				ok = assemblePathSlice(rows, cols, xs, ys, zs, px, py,
					outX, outY, outZ, err);
			break;
		}
		case mSectionEntry::kPointList:
			ok = assemblePointListSlice(rows, cols, xs, ys, zs, entry.points,
				outX, outY, outZ, err);
			break;
		default:
		{
			//阶次截取（R53 口径；含未知类型回退——防御脏 type 不崩）
			const int col = resolveColumn(rows, cols, xs, ys, zs,
				entry.value, entry.tolerance);
			if (col >= 0)
			{
				assembleSlice(rows, cols, xs, ys, zs, col, outX, outY, outZ);
				ok = true;
			}
			else
				err = QStringLiteral("容差范围内无匹配网格列");
			break;
		}
		}
		if (!ok)
		{
			outX.clear();
			outY.clear();
			outZ.clear();
			if (errMsg)
				*errMsg = err;
		}
		return ok;
	}
}
