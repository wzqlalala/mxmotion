#include "mWaterfallCore.h"
#include "mCurveWeighting.h"   //A/C 计权增益（IEC 60651/61672，与 2D 计权同源）

//QT
#include <QtGlobal>
#include <cmath>
#include <limits>
#include <vector>
#include <algorithm>

namespace PostCurve
{
	namespace
	{
		constexpr double kPi = 3.14159265358979323846;

		//基-2 迭代 FFT（n 须为 2 的幂；正变换，结果未归一化）。与自研引擎
		//mCurveMathFunctions 匿名命名空间内 fftRadix2 同式——该实现位于
		//匿名命名空间不可跨译码单元消费，本核心按"自研引擎数学为准、零新第三
		//方依赖"口径内网同式拷口（旋转因子按角度直接计算，避免递推累积误差）
		void fftRadix2(std::vector<double>& re, std::vector<double>& im)
		{
			const size_t n = re.size();
			//位反转重排
			for (size_t i = 1, j = 0; i < n; ++i)
			{
				size_t bit = n >> 1;
				for (; j & bit; bit >>= 1)
					j ^= bit;
				j ^= bit;
				if (i < j)
				{
					std::swap(re[i], re[j]);
					std::swap(im[i], im[j]);
				}
			}
			for (size_t len = 2; len <= n; len <<= 1)
			{
				const size_t half = len >> 1;
				for (size_t i = 0; i < n; i += len)
				{
					for (size_t k = 0; k < half; ++k)
					{
						//旋转因子按角度直接计算（避免逐次递推的累积误差）
						const double ang = -2.0 * kPi * double(k) / double(len);
						const double wr = std::cos(ang);
						const double wi = std::sin(ang);
						const double ur = re[i + k];
						const double ui = im[i + k];
						const double vr = re[i + k + half] * wr - im[i + k + half] * wi;
						const double vi = re[i + k + half] * wi + im[i + k + half] * wr;
						re[i + k] = ur + vr;
						im[i + k] = ui + vi;
						re[i + k + half] = ur - vr;
						im[i + k + half] = ui - vi;
					}
				}
			}
		}

		//采样长度合法性：2 的幂且 8..65536（谱至少 5 格；上限防内存失控）
		bool validSampleSize(int n)
		{
			return n >= 8 && n <= 65536 && (n & (n - 1)) == 0;
		}

		//曲线侧预处理结果：剔除非有限 X 点后的等长两列（Y 非有限保留=断口）
		struct PreparedSeries
		{
			QVector<double> xs;
			QVector<double> ys;
			bool ok = false;
			QString err;
		};

		//曲线侧预处理：剔 X 非有限点（无时间定位语义），X 须严格递增
		//（线性插值无意义即拒绝）；name 用于中文错误定位
		PreparedSeries prepareSeries(const QVector<double>& xs, const QVector<double>& ys,
			const QString& name)
		{
			PreparedSeries out;
			const int nPts = qMin(xs.size(), ys.size());
			for (int i = 0; i < nPts; ++i)
			{
				if (!qIsFinite(xs.at(i)))
					continue;   //X 非有限点剔除
				if (!out.xs.isEmpty() && xs.at(i) <= out.xs.last())
				{
					out.err = QStringLiteral("%1曲线 X 须为严格递增时间序列（发现重复或倒退点）").arg(name);
					return out;
				}
				out.xs.append(xs.at(i));
				out.ys.append(ys.at(i));
			}
			if (out.xs.size() < 2)
			{
				out.err = QStringLiteral("%1曲线有效点不足（少于 2 点）").arg(name);
				return out;
			}
			out.ok = true;
			return out;
		}

		//中位步长（X 严格递增前提下 diffs 的中位数——偶数个取中间两值均值）
		double medianStep(const QVector<double>& xs)
		{
			const int n = xs.size();
			QVector<double> diffs;
			diffs.reserve(n - 1);
			for (int i = 1; i < n; ++i)
				diffs.append(xs.at(i) - xs.at(i - 1));
			std::sort(diffs.begin(), diffs.end());
			const int m = diffs.size();
			if (m == 0)
				return 0.0;
			return (m % 2 == 1) ? diffs.at(m / 2)
				: 0.5 * (diffs.at(m / 2 - 1) + diffs.at(m / 2));
		}

		//线性插值取值（单调网格二分定位；两邻点任一非有限 → NaN 断口口径；
		//越出数据界 → NaN——输入曲线覆盖不到的时段不外推）
		double interpAt(const QVector<double>& xs, const QVector<double>& ys, double t)
		{
			const int n = xs.size();
			if (n == 0 || !qIsFinite(t))
				return std::numeric_limits<double>::quiet_NaN();
			if (t < xs.first() || t > xs.last())
				return std::numeric_limits<double>::quiet_NaN();
			int lo = 0, hi = n - 1;
			while (hi - lo > 1)
			{
				const int mid = (lo + hi) / 2;
				if (xs.at(mid) <= t)
					lo = mid;
				else
					hi = mid;
			}
			const double x0 = xs.at(lo), x1 = xs.at(hi);
			if (qIsNaN(ys.at(lo)) || qIsNaN(ys.at(hi)))
				return std::numeric_limits<double>::quiet_NaN();
			if (x1 <= x0)   //防御（严格递增前置已保证，双保险）
				return ys.at(lo);
			const double r = (t - x0) / (x1 - x0);
			return ys.at(lo) + r * (ys.at(hi) - ys.at(lo));
		}

		//响应侧均匀化：均匀（步长相对偏离 ≤1e-6）原样直通；非均匀线性重采样
		//到均匀网格（分辨率=中位步长，Summary.dt 留痕）；段内含非有限点 → NaN
		struct UniformSeries
		{
			QVector<double> xs;   //均匀网格时间
			QVector<double> ys;
			double dt = 0.0;      //网格步长
		};

		UniformSeries uniformize(const QVector<double>& xs, const QVector<double>& ys)
		{
			UniformSeries out;
			const double res = medianStep(xs);
			out.dt = res;
			bool uniform = res > 0.0;
			if (uniform)
			{
				for (int i = 1; i < xs.size(); ++i)
				{
					if (std::fabs((xs.at(i) - xs.at(i - 1)) - res) > 1e-6 * res)
					{
						uniform = false;
						break;
					}
				}
			}
			if (uniform)
			{
				out.xs = xs;
				out.ys = ys;
				return out;
			}
			//重采样：t_j = x_first + j·res，j=0..M-1（末端不足一格即止）
			const double t0 = xs.first();
			const double t1 = xs.last();
			const int m = int(std::floor((t1 - t0) / res + 1e-9)) + 1;
			out.xs.reserve(m);
			out.ys.reserve(m);
			for (int j = 0; j < m; ++j)
			{
				const double t = t0 + double(j) * res;
				out.xs.append(t);
				out.ys.append(interpAt(xs, ys, t));
			}
			return out;
		}
	}

	QVector<double> mWaterfallCore::windowCoefficients(int windowType, int n)
	{
		QVector<double> w(n);
		if (n <= 0)
			return w;
		if (n == 1)
		{
			w[0] = 1.0;
			return w;
		}
		//对称式 n-1 分母（与 mCurveMathFunctions 频谱目录 hanning/hamming/
		//welch/blackman 既有窗系数同式）；越界档位按矩形兜底
		switch (windowType)
		{
		case 1:   //汉窗(Hanning)：0.5(1-cos(2πk/(n-1)))
			for (int k = 0; k < n; ++k)
				w[k] = 0.5 * (1.0 - std::cos(2.0 * kPi * double(k) / double(n - 1)));
			break;
		case 2:   //汉明(Hamming)：0.54-0.46cos(2πk/(n-1))
			for (int k = 0; k < n; ++k)
				w[k] = 0.54 - 0.46 * std::cos(2.0 * kPi * double(k) / double(n - 1));
			break;
		case 3:   //韦尔奇(Welch)：1-((k-half)/half)²，half=(n-1)/2
		{
			const double half = double(n - 1) / 2.0;
			for (int k = 0; k < n; ++k)
			{
				const double r = (double(k) - half) / half;
				w[k] = 1.0 - r * r;
			}
			break;
		}
		case 4:   //布莱克曼(Blackman)：0.42-0.5cos(2πk/(n-1))+0.08cos(4πk/(n-1))
			for (int k = 0; k < n; ++k)
			{
				const double t = 2.0 * kPi * double(k) / double(n - 1);
				w[k] = 0.42 - 0.5 * std::cos(t) + 0.08 * std::cos(2.0 * t);
			}
			break;
		default:  //0 矩形（含越界兜底）
			for (int k = 0; k < n; ++k)
				w[k] = 1.0;
			break;
		}
		return w;
	}

	bool mWaterfallCore::computeWaterfall(const mWaterfallInput& input, mWaterfallResult& result)
	{
		//--- 入参静态校验（中文可读，result.err 带原因） ---
		if (!validSampleSize(input.sampleSize))
		{
			result.err = QStringLiteral("采样长度须为 2 的幂（64/128/.../4096）");
			return false;
		}
		if (input.specType != mWaterfallInput::kSpecFrequency
			&& input.specType != mWaterfallInput::kSpecOrder)
		{
			result.err = QStringLiteral("绘图类型不支持（仅「频率」「阶次(缩放)」翻活）");
			return false;
		}
		if (input.sliceAxis != mWaterfallInput::kAxisTime
			&& input.sliceAxis != mWaterfallInput::kAxisInput)
		{
			result.err = QStringLiteral("切片坐标不支持（仅「时间」「输入幅值」）");
			return false;
		}
		if (!input.useSliceCount && !(input.sliceStep > 0.0) )
		{
			result.err = QStringLiteral("切片步长须为正数");
			return false;
		}
		if (input.useSliceCount && input.sliceCount <= 0)
		{
			result.err = QStringLiteral("切片数量须为正整数");
			return false;
		}

		//响应与输入侧预处理（剔 X 非有限点/严格递增校验）
		const PreparedSeries resp = prepareSeries(input.respX, input.respY, QStringLiteral("响应"));
		if (!resp.ok)
		{
			result.err = resp.err;
			return false;
		}
		const bool needInput = input.specType == mWaterfallInput::kSpecOrder
			|| input.sliceAxis == mWaterfallInput::kAxisInput;
		PreparedSeries inp;
		if (needInput)
		{
			inp = prepareSeries(input.inpX, input.inpY, QStringLiteral("输入"));
			if (!inp.ok)
			{
				result.err = inp.err;
				return false;
			}
		}

		//响应均匀化（非均匀线性重采样，分辨率=中位步长；Summary.dt 留痕）
		const UniformSeries grid = uniformize(resp.xs, resp.ys);
		const int nPts = grid.xs.size();
		const double res = grid.dt;
		if (!(res > 0.0) || nPts < input.sampleSize)
		{
			result.err = QStringLiteral("切片样本不足：响应有效点 %1 少于采样长度 %2")
				.arg(nPts).arg(input.sampleSize);
			return false;
		}
		const double fs = 1.0 / res;   //等效采样率（Hz）

		//切片窗（Y 侧 From/To 归正与默认全范围；index 空间 [i0..i1]）
		double fromY = input.fromY, toY = input.toY;
		if (fromY > toY)
			std::swap(fromY, toY);   //颠倒自动归正
		const bool yWindowed = qIsFinite(fromY) && qIsFinite(toY) && toY > fromY;
		int i0 = 0, i1 = nPts - 1;
		if (yWindowed)
		{
			//窗界钳入网格（首个 ≥fromY / 最后一个 ≤toY 的格点下标）
			i0 = int(std::ceil((fromY - grid.xs.first()) / res - 1e-9));
			i1 = int(std::floor((toY - grid.xs.first()) / res + 1e-9));
			i0 = qBound(0, i0, nPts - 1);
			i1 = qBound(0, i1, nPts - 1);
		}
		const int span = i1 - i0 + 1 - input.sampleSize;   //窗起点可行偏移量
		if (span < 0)
		{
			result.err = QStringLiteral("切片样本不足：切片窗内有效样本 %1 少于采样长度 %2")
				.arg(i1 - i0 + 1).arg(input.sampleSize);
			return false;
		}

		//谱轴（X 侧 From/To）：频率型=裁剪输出列；阶次型=重采样目标轴
		double fromX = input.fromX, toX = input.toX;
		if (fromX > toX)
			std::swap(fromX, toX);
		const bool xCropped = qIsFinite(fromX) && qIsFinite(toX) && toX > fromX;

		//谱格总表（裁剪前 K=采样长度/2+1，频率格 f_k=k·Δf）
		const int K = input.sampleSize / 2 + 1;
		const double df = fs / double(input.sampleSize);
		QVector<int> keptBins;   //频率型保留格下标
		if (input.specType == mWaterfallInput::kSpecFrequency)
		{
			for (int k = 0; k < K; ++k)
			{
				if (!xCropped)
					keptBins.append(k);
				else
				{
					const double f = double(k) * df;
					if (f >= fromX && f <= toX)
						keptBins.append(k);
				}
			}
			if (keptBins.isEmpty())
			{
				result.err = QStringLiteral("谱轴裁剪范围 [%1, %2] Hz 内无输出列")
					.arg(fromX).arg(toX);
				return false;
			}
		}
		else
		{
			if (!xCropped)
			{
				//默认全范围=[0, 最大阶次]——占位，最大阶次在切片循环后落定
				//（两遍切片：先收集 f_input 定 maxOrder，再统一重采样）
			}
		}

		//切片起点表（index 空间）
		QVector<int> starts;
		if (input.useSliceCount)
		{
			//数量 N：等跨度布于窗可行偏移 [0..span]（N=1 落窗首）
			const int n = input.sliceCount;
			for (int i = 0; i < n; ++i)
			{
				const int off = (n == 1) ? 0
					: int(std::lround(double(i) * double(span) / double(n - 1)));
				starts.append(i0 + qBound(0, off, span));
			}
		}
		else
		{
			//步长 s（时间单位 → 格点步进）：自窗首步进，窗口越过窗尾即止
			const int stepIdx = qMax(1, int(std::lround(input.sliceStep / res)));
			for (int off = 0; off <= span; off += stepIdx)
				starts.append(i0 + off);
		}
		if (starts.isEmpty())
		{
			result.err = QStringLiteral("切片参数未产出任何切片");
			return false;
		}

		//窗系数与归一化常量（Σw/Σw² 全窗一次）
		const QVector<double> w = windowCoefficients(input.windowType, input.sampleSize);
		double sumW = 0.0, sumW2 = 0.0;
		for (int i = 0; i < input.sampleSize; ++i)
		{
			sumW += w.at(i);
			sumW2 += w.at(i) * w.at(i);
		}
		const double nw = sumW2 / double(input.sampleSize);   //NW=Σw²/N
		if (!(sumW > 0.0) || !(sumW2 > 0.0))
		{
			result.err = QStringLiteral("窗系数异常（全零窗）");
			return false;
		}

		//--- 第一遍（阶次型默认全轴需要 maxOrder）：逐切片装窗/加窗/FFT/单边谱 ---
		const int rows = starts.size();
		QVector<double> rowFIn(rows);        //每切片 f_input（Hz；无效=NaN）
		QVector<double> rowY(rows);          //行 Y 轴（时间/输入幅值原值）
		QVector<bool> rowPoisoned(rows);     //整行 NaN 断口标记
		QVector<std::vector<double>> specs(rows);   //每切片单边谱幅值（线性域）
		double maxFIn = 0.0;
		int validFInCount = 0;
		int skipped = 0;
		{
			std::vector<double> re(input.sampleSize), im(input.sampleSize);
			for (int r = 0; r < rows; ++r)
			{
				const int startIdx = starts.at(r);
				const int centerIdx = startIdx + input.sampleSize / 2;   //切片中心（右中位样本）
				const double tCenter = grid.xs.at(centerIdx);

				//行 Y 值：时间=切片中心时间；输入幅值=中心时间插值原值（原单位，
				//RPM 勾选不改行 Y——/60 仅参与阶次归一）
				double yRow = tCenter;
				if (input.sliceAxis == mWaterfallInput::kAxisInput)
					yRow = interpAt(inp.xs, inp.ys, tCenter);

				//毒化判定：窗内任一 Y 非有限（断口口径，R54 需求"切片窗口内含
				//非有限点→该切片整行 NaN"）或行值/阶次归一无效
				bool poisoned = !qIsFinite(yRow);
				if (!poisoned)
				{
					for (int i = 0; i < input.sampleSize; ++i)
					{
						if (!qIsFinite(grid.ys.at(startIdx + i)))
						{
							poisoned = true;
							break;
						}
					}
				}
				double fInHz = std::numeric_limits<double>::quiet_NaN();
				if (!poisoned && needInput)
				{
					fInHz = interpAt(inp.xs, inp.ys, tCenter);
					if (input.inputIsRPM)
						fInHz /= 60.0;   //RPM/60=RPS(Hz)（HG scale-by-60 反向口径）
					if (!qIsFinite(fInHz) || fInHz <= 0.0)
						poisoned = true;   //阶次归一分母无效
				}

				if (poisoned)
				{
					//整行 NaN（行照常产出保网格形状，断口可见）
					rowPoisoned[r] = true;
					rowY[r] = qIsFinite(yRow) ? yRow
						: std::numeric_limits<double>::quiet_NaN();
					rowFIn[r] = std::numeric_limits<double>::quiet_NaN();
					specs[r].assign(K, 0.0);
					++skipped;
					continue;
				}

				if (needInput)
				{
					rowFIn[r] = fInHz;
					maxFIn = std::max(maxFIn, fInHz);
					++validFInCount;
				}
				rowY[r] = yRow;
				rowPoisoned[r] = false;

				//装窗+加窗+FFT
				for (int i = 0; i < input.sampleSize; ++i)
				{
					const double v = grid.ys.at(startIdx + i);
					re[size_t(i)] = v * w.at(i);
					im[size_t(i)] = 0.0;
				}
				fftRadix2(re, im);

				//单边谱（线性域；DC/Nyquist 不加倍；幅值类型三选一）
				specs[r].assign(K, 0.0);
				for (int k = 0; k < K; ++k)
				{
					const double mag = std::hypot(re[size_t(k)], im[size_t(k)]);
					const bool edge = (k == 0 || k == K - 1);   //DC 与 Nyquist 不加倍
					switch (input.ampType)
					{
					case 1:   //功率谱密度：2|Xw|²/(fs·N·NW)（NW=Σw²/N）
					{
						const double c = (edge ? 1.0 : 2.0)
							/ (fs * double(input.sampleSize) * nw);
						specs[r][size_t(k)] = c * mag * mag;
						break;
					}
					case 2:   //自谱：2|Xw|²/Σw²（RMS 幅值平方）
					{
						const double c = (edge ? 1.0 : 2.0) / sumW2;
						specs[r][size_t(k)] = c * mag * mag;
						break;
					}
					default:  //幅值谱（FFT Peak）：2|Xw|/Σw（相干增益修正）
					{
						const double c = (edge ? 1.0 : 2.0) / sumW;
						specs[r][size_t(k)] = c * mag;
						break;
					}
					}
				}
			}
		}

		//阶次型：落定阶次轴（默认全范围=[0, maxOrder=fNyq/max(f_input)]）
		double ordFrom = fromX, ordTo = toX;
		if (input.specType == mWaterfallInput::kSpecOrder)
		{
			if (validFInCount == 0 || !(maxFIn > 0.0))
			{
				result.err = QStringLiteral("输入曲线在全部切片中心均无效（阶次归一无分母）");
				return false;
			}
			if (!xCropped)
			{
				ordFrom = 0.0;
				ordTo = (fs / 2.0) / maxFIn;
			}
		}

		//全部切片无效统一拒绝（频率型/阶次型同口径——声明见头文件主入口与
		//非有限毒化段"全部切片无效 → 拒绝（无有效内容不落盘）"；页面已有
		//警告框路径，全 NaN 断口瀑布不产出。阶次型上方专属检查先行带
		//f_input 专属原因，其余全部毒化路径落本检查）
		if (skipped == rows)
		{
			result.err = QStringLiteral("全部切片无效（切片窗内含非有限点或输入无效），未生成瀑布");
			return false;
		}

		//--- 输出列轴与逐列装配 ---
		int cols = 0;
		QVector<double> xsOut;
		if (input.specType == mWaterfallInput::kSpecFrequency)
		{
			cols = keptBins.size();
			xsOut.reserve(cols);
			for (int k : keptBins)
				xsOut.append(double(k) * df);
		}
		else
		{
			cols = K;
			xsOut.reserve(cols);
			for (int k = 0; k < K; ++k)
				xsOut.append(ordFrom + (ordTo - ordFrom) * double(k) / double(K - 1));
		}

		QVector<double> zs(rows * cols);
		for (int r = 0; r < rows; ++r)
		{
			const double nan = std::numeric_limits<double>::quiet_NaN();
			if (rowPoisoned[r])
			{
				for (int c = 0; c < cols; ++c)
					zs[r * cols + c] = nan;
				continue;
			}
			const std::vector<double>& spec = specs.at(r);
			for (int c = 0; c < cols; ++c)
			{
				double v = 0.0;
				if (input.specType == mWaterfallInput::kSpecFrequency)
				{
					v = spec[size_t(keptBins.at(c))];
				}
				else
				{
					//阶次重采样：谱横值 o_k=f_k/f_input=k·(Δf/f_in) 随 k 单调增，
					//目标轴线性插值；目标轴越出该切片 [0, o_K-1] → NaN 断口
					const double target = xsOut.at(c);
					const double oLast = (double(K - 1) * df) / rowFIn.at(r);
					if (target < 0.0 || target > oLast)
					{
						v = nan;
					}
					else
					{
						//o_k 等距（步 df/f_in）：格点定位取整邻近两点线性插值
						const double step = df / rowFIn.at(r);
						const double pos = target / step;   //o_k = k·step
						const int kLo = int(std::floor(pos));
						const int kHi = qMin(K - 1, kLo + 1);
						const double frac = pos - double(kLo);
						const double v0 = spec[size_t(kLo)];
						const double v1 = spec[size_t(kHi)];
						if (!qIsFinite(v0) || !qIsFinite(v1))
							v = nan;
						else
							v = v0 + frac * (v1 - v0);
					}
				}
				//频率计权（作用于最终谱值）：无=原值/DB=20log10/DBA/DBC=先
				//mCurveWeighting A/C 线性增益再 20log10；非正值 → NaN 断口
				if (qIsFinite(v))
				{
					if (input.ampScale == 3)      //dB
						v = (v > 0.0) ? 20.0 * std::log10(v) : nan;
					else if (input.ampScale == 1 || input.ampScale == 2)
					{
						//A/C 计权增益（IEC 60651/61672，与 2D A/C 计权同源）
						const double fRef = (input.specType == mWaterfallInput::kSpecFrequency)
							? xsOut.at(c)                                   //频率格 Hz
							: xsOut.at(c) * rowFIn.at(r);                   //阶次→等效频率
						const double gain = PostCurve::weightGain(
							input.ampScale == 1 ? 1 : 3, fRef);
						v = (v > 0.0) ? 20.0 * std::log10(v * gain) : nan;
					}
				}
				zs[r * cols + c] = v;
			}
		}

		//--- 汇出 ---
		result.rows = rows;
		result.cols = cols;
		result.xs = xsOut;
		result.ys = rowY;
		result.zs = zs;
		result.summary.df = df;
		result.summary.fNyquist = fs / 2.0;
		result.summary.maxOrder = (input.specType == mWaterfallInput::kSpecOrder)
			? (fs / 2.0) / maxFIn : 0.0;
		result.summary.nPoints = nPts;
		result.summary.dt = res;
		result.summary.skippedSlices = skipped;
		result.err.clear();
		return true;
	}
}
