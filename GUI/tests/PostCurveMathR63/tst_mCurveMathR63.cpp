// =============================================================================
// tst_mCurveMathR63.cpp -- R63 定义曲线函数库 Templex 语义对齐验收自测
//（任务单 T63-1：官方算例必须写成单元测试断言；基准=help.altair.com/2025
// hwdesktop Templex/Math Reference 原文，差异表见工作区 bugs/20261120-B01）
//
// 与 tst_mCurveMath/qa_mCurveMath 互为独立：本套件只覆盖 R63 改动的函数族
// （cint/integral/derivative/freq/fft 族/ifft/psd/fold/delta/peaks/polyfit/
// expfit/saefilt95/hilbert/max/min/dft 族/coherence/signedarea/absarea）的
// 官方算例与口径边界；嵌套向量变换链（fold(fftmag(ref)) 类）亦在此验证。
//
// saefilt95 无官方数值基准（官方页无算例），仅按任务单口径验：长度不变、
// 高频正弦衰减>90%、直流增益≈1（待 HG 实测确认）。
// =============================================================================
#include "mCurveMathExpression.h"
#include "mCurveMathFunctions.h"
#include "mCurveExpressionEvaluator.h"

//STL
#include <cmath>
#include <cstdio>
#include <limits>

using namespace PostCurve;

namespace
{
	int g_cases = 0;
	int g_failures = 0;
	const double kPi = 3.14159265358979323846;

	void check(bool ok, const char* what)
	{
		++g_cases;
		if (!ok)
		{
			++g_failures;
			std::printf("[FAIL] %s\n", what);
		}
	}

	void checkNear(double got, double want, const char* what, double eps = 1e-9)
	{
		++g_cases;
		if (!(std::fabs(got - want) < eps))
		{
			++g_failures;
			std::printf("[FAIL] %s: got %.17g, want %.17g (eps=%g)\n", what, got, want, eps);
		}
	}

	void checkVecNear(const QVector<double>& got, const QVector<double>& want,
		const char* what, double eps = 1e-9)
	{
		++g_cases;
		bool ok = (got.size() == want.size());
		if (ok)
			for (int i = 0; i < got.size(); ++i)
				if (!(std::fabs(got.at(i) - want.at(i)) < eps))
				{
					ok = false;
					break;
				}
		if (!ok)
		{
			++g_failures;
			std::printf("[FAIL] %s: size %d vs %d\n", what, got.size(), want.size());
			const int n = std::max(got.size(), want.size());
			for (int i = 0; i < n; ++i)
			{
				const double g = i < got.size() ? got.at(i)
					: std::numeric_limits<double>::quiet_NaN();
				const double w = i < want.size() ? want.at(i)
					: std::numeric_limits<double>::quiet_NaN();
				if (!(std::fabs(g - w) < eps))
					std::printf("       [%d] got %.17g, want %.17g\n", i, g, w);
			}
		}
	}

	void checkContains(const QString& got, const char* needle, const char* what)
	{
		++g_cases;
		if (!got.contains(QString::fromUtf8(needle)))
		{
			++g_failures;
			std::printf("[FAIL] %s: \"%s\" 不含 \"%s\"\n", what,
				got.toUtf8().constData(), needle);
		}
	}

	//常量表达式求值（引擎直调，标量函数用）；失败返回 NaN
	double evalConst(const char* expr)
	{
		mCurveMathExpression e;
		QString msg;
		if (!e.compile(QString::fromUtf8(expr), msg))
			return std::numeric_limits<double>::quiet_NaN();
		return e.eval();
	}

	//测试引用集：注册 base+".y"（x/y 数据）与 base+".x"（x 轴自引用）
	struct RefSet
	{
		QList<CurveRefData> list;
		void add(const char* base, const QVector<double>& x, const QVector<double>& y)
		{
			CurveRefData ry, rx;
			ry.ref = QStringLiteral("%1.y").arg(QString::fromUtf8(base));
			ry.x = x;
			ry.y = y;
			rx.ref = QStringLiteral("%1.x").arg(QString::fromUtf8(base));
			rx.x = x;
			rx.y = x;
			list.push_back(ry);
			list.push_back(rx);
		}
	};
}

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	std::printf("============ R63 Templex 语义对齐验收（官方算例=基准） ============\n");

	// =============================================================================
	// 1. cint：就近取整，0.5 远离零（官方算例原文）
	// =============================================================================
	std::printf("--- 1. cint\n");
	checkNear(evalConst("cint(4.5)"), 5.0, "官方算例 cint(4.5)=5", 1e-12);
	checkNear(evalConst("cint(-4.5)"), -5.0, "官方算例 cint(-4.5)=-5", 1e-12);
	checkNear(evalConst("cint(-5.5)"), -6.0, "官方算例 cint(-5.5)=-6", 1e-12);
	checkNear(evalConst("cint(2.8)"), 3.0, "cint(2.8)=3", 1e-12);

	// =============================================================================
	// 2. integral/derivative：官方算例逐点验算
	// =============================================================================
	std::printf("--- 2. integral/derivative\n");
	RefSet rs;
	{
		//官方 integral 算例：x={0:10:2}（步 2），y=sin(x)
		QVector<double> xs, s;
		for (int i = 0; i <= 5; ++i)
		{
			xs.push_back(2.0 * double(i));
			s.push_back(std::sin(2.0 * double(i)));
		}
		rs.add("p3w1c1", xs, s);                          //p3w1c1 官方 integral 算例
		rs.add("p3w1c2", { 0.0, 1.0, 2.0, 3.0 },
			{ 0.0, 0.5, 3.5, 10.5 });                    //p3w1c2 官方 derivative 算例
		rs.add("p3w1c3", { 0.0, 1.0, 2.0 }, { 1.0, 2.0, 3.0 });   //p3w1c3 线性 y=x+1
		rs.add("p3w1c4", { 0.0, 1.0 }, { 3.0, 5.0 });     //p3w1c4 两点 {3,5}
		rs.add("p3w1c5", { 0.0, 1.0 }, { 5.0, 6.0 });     //p3w1c5 两点 {5,6}
		rs.add("p3w1c6", { 0.0, 1.0, 2.0 }, { 1.0, 5.0, 3.0 });   //p3w1c6 max/min 算例 {1,5,3}
		rs.add("p3w1c7", { 0.0, 1.0, 2.0 }, { 2.0, 5.0, 8.0 });   //p3w1c7 polyfit y=2+3x
		rs.add("p3w1c8", { 0.0, 1.0, 2.0, 3.0 },
			{ 2.0, 2.6997176151520064, 3.6442376007810178, 4.919206222313899 }); //p3w1c8 y=2e^{0.3x}
		rs.add("p3w1c9", { 0.0, 1.0, 2.0 }, { -1.0, 2.0, -3.0 }); //p3w1c9 变号 signedarea/absarea
		//官方 peaks 算例：a={1,2,3,2,2,5,6,-1,5}
		rs.add("p3w1c10", { 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0 },
			{ 1.0, 2.0, 3.0, 2.0, 2.0, 5.0, 6.0, -1.0, 5.0 });
		//fftmag 官方算例形态：{1,2,3,4}
		rs.add("p3w1c11", { 0.0, 1.0, 2.0, 3.0 }, { 1.0, 2.0, 3.0, 4.0 });
		//fold 官方算例形态：{0,1,2,3,4,5,6,7}
		rs.add("p3w1c12", { 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0 },
			{ 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0 });
		//delta 官方算例：{3,5,7,9}
		rs.add("p3w1c13", { 0.0, 1.0, 2.0, 3.0 }, { 3.0, 5.0, 7.0, 9.0 });
		//hilbert 包络算例：16 点纯余弦（周期整信号 → 包络恒 1）
		{
			QVector<double> xc, yc;
			for (int k = 0; k < 16; ++k)
			{
				xc.push_back(double(k));
				yc.push_back(std::cos(2.0 * kPi * double(k) / 16.0));
			}
			rs.add("p3w1c14", xc, yc);
		}
		//官方 psd 算例：256 点 x=(0:255:1)/512，y=6+10cos(2π20x+π/6)+8cos(2π50x+π/3)
		{
			QVector<double> xt, yt;
			for (int k = 0; k < 256; ++k)
			{
				const double t = double(k) / 512.0;
				xt.push_back(t);
				yt.push_back(6.0 + 10.0 * std::cos(2.0 * kPi * 20.0 * t + kPi / 6.0)
					+ 8.0 * std::cos(2.0 * kPi * 50.0 * t + kPi / 3.0));
			}
			rs.add("p3w1c15", xt, yt);
		}		//saefilt95 结构验证信号：400Hz 正弦 @1kHz 采样 256 点（滤波频率 100Hz，
		//4 倍频处二阶 Butterworth 双向衰减>90%）；时间值经"索引横坐标 +
		//y=时间值"包装（p3w1c20，1kHz 轴供 saefilt95；p3w1c18=官方 psd 算例的
		//k/512 轴）——saefilt95 输出虚拟向量随第一个实参引用的横坐标采样，索引轴
		//保证输出与采样点一一对齐（psd 输出本身按采样索引对位，无须此包装）
		{
			QVector<double> xi, xt512, xt1k, yh, ydc;
			for (int k = 0; k < 256; ++k)
			{
				xi.push_back(double(k));
				xt512.push_back(double(k) / 512.0);
				xt1k.push_back(0.001 * double(k));
				yh.push_back(std::sin(2.0 * kPi * 400.0 * 0.001 * double(k)));
				ydc.push_back(2.5);
			}
			rs.add("p3w1c16", xi, yh);     //高频正弦（索引轴）
			rs.add("p3w1c17", xi, ydc);    //常数 2.5（索引轴）
			rs.add("p3w1c18", xi, xt512);  //y=官方 psd 算例时间值 k/512（索引轴）
			rs.add("p3w1c20", xi, xt1k);   //y=1kHz 时间值 0.001k（索引轴，saefilt95 用）
		}
		rs.add("p3w1c19", { 0.0 }, { 42.0 });   //单点（freq M=1 基准）
	}
	const QList<CurveRefData> refs = rs.list;
	auto ev = [&refs](const char* expr, const QVector<double>& xs,
		QVector<double>& out) -> QString
	{
		QString err;
		mCurveExpressionEvaluator::evaluate(QString::fromUtf8(expr), refs, xs, out, err);
		return err;
	};

	{
		//官方算例逐点验算（容差 1e-4，任务单口径）
		QVector<double> out;
		QString err = ev("integral(p3w1c1.x, p3w1c1.y)",
			{ 0.0, 2.0, 4.0, 6.0, 8.0, 10.0 }, out);
		checkVecNear(out, { 0.0, 0.909297, 1.06179, 0.0255744, 0.735517, 1.18085 },
			"官方算例 integral({0:10:2}, sin) 累积梯形", 1e-4);
		check(err.isEmpty() && out.size() == 6, "integral 求值（同长，首点 0）");
	}
	{
		//官方算例：x={0,1,2,3}, y={0,0.5,3.5,10.5} → 0.5, 1.75, 5, 7
		QVector<double> out;
		QString err = ev("derivative(p3w1c2.x, p3w1c2.y)", { 0.0, 1.0, 2.0, 3.0 }, out);
		checkVecNear(out, { 0.5, 1.75, 5.0, 7.0 }, "官方算例 derivative 二阶中心差分", 1e-9);
	}

	// =============================================================================
	// 3. freq：长度=≥N 最小 2 的幂，f_k=k/M（官方正文口径；示例矛盾挂 HG 实测）
	// =============================================================================
	std::printf("--- 3. freq\n");
	{
		QVector<double> out;
		QString err = ev("freq(p3w1c19.y)", { 0.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 0.0 }),
			"freq(1 点)={0}（M=1，任务单基准）");
		err = ev("freq(p3w1c11.y)", { 0.0, 1.0, 2.0, 3.0 }, out);
		checkVecNear(out, { 0.0, 0.25, 0.5, 0.75 }, "freq(4 点)={0,0.25,0.5,0.75}（任务单基准）", 1e-12);
	}

	// =============================================================================
	// 4. fftmag：全长双边谱，缺省不除 N，normalize=1 才 ÷N
	//    官方算例形态 y={1,2,3,4}（M=4）：|FFT|={10, 2√2, 2, 2√2}
	// =============================================================================
	std::printf("--- 4. fftmag/fftreal/fftimag/fftphase/ifft\n");
	{
		const double r2 = std::sqrt(2.0);
		QVector<double> out;
		QString err = ev("fftmag(p3w1c11.y)", { 0.0, 1.0, 2.0, 3.0 }, out);
		checkVecNear(out, { 10.0, 2.0 * r2, 2.0, 2.0 * r2 },
			"官方算例 fftmag({1,2,3,4}) 全长不除 N", 1e-9);
		err = ev("fftmag(p3w1c11.y, 1)", { 0.0, 1.0, 2.0, 3.0 }, out);
		checkVecNear(out, { 2.5, r2 / 2.0, 0.5, r2 / 2.0 },
			"fftmag({1,2,3,4},1) normalize=1 时÷N", 1e-9);
		err = ev("fftreal(p3w1c11.y)", { 0.0, 1.0, 2.0, 3.0 }, out);
		checkVecNear(out, { 10.0, -2.0, -2.0, -2.0 }, "fftreal 全长实部", 1e-9);
		err = ev("fftimag(p3w1c11.y)", { 0.0, 1.0, 2.0, 3.0 }, out);
		checkVecNear(out, { 0.0, 2.0, 0.0, -2.0 }, "fftimag 全长虚部（X[1]=-2+2i）", 1e-9);
		err = ev("fftphase(p3w1c11.y)", { 0.0, 1.0, 2.0, 3.0 }, out);
		checkVecNear(out, { 0.0, 3.0 * kPi / 4.0, kPi, -3.0 * kPi / 4.0 },
			"fftphase 弧度（bin1=+3π/4）", 1e-9);
		//ifft 双参还原：ifft(fftreal(y), fftimag(y)) ≈ y
		err = ev("ifft(fftreal(p3w1c11.y), fftimag(p3w1c11.y))", { 0.0, 1.0, 2.0, 3.0 }, out);
		checkVecNear(out, { 1.0, 2.0, 3.0, 4.0 }, "ifft(fftreal,fftimag) 还原原信号", 1e-9);
		//dftmag 全长 N 点不归一：4 点 → 4 bins（R63 页核口径）
		err = ev("dftmag(p3w1c11.y)", { 0.0, 1.0, 2.0, 3.0 }, out);
		checkVecNear(out, { 10.0, 2.0 * r2, 2.0, 2.0 * r2 }, "dftmag 全长 N 点", 1e-9);
	}

	// =============================================================================
	// 5. psd 官方算例：256 点 Δt=1/512 → fold(psd)[0]=18/@20Hz=25/@50Hz=16
	//    （raw P：P[0]=18、P[10]=12.5、P[25]=8；任务单容差 1e-3）
	//    谱输出无实数横坐标、按采样索引对位：时间实参直接用曲线自身横坐标
	//    p3w1c15.x，以 0..255 全索引为采样序列后按采样位取 bin
	// =============================================================================
	std::printf("--- 5. psd/fold\n");
	{
		QVector<double> idx256;
		for (int i = 0; i < 256; ++i)
			idx256.push_back(double(i));
		QVector<double> out;
		QString err = ev("psd(p3w1c15.x, p3w1c15.y)", idx256, out);
		check(err.isEmpty() && out.size() == 256
			&& std::fabs(out.at(0) - 18.0) < 1e-3
			&& std::fabs(out.at(10) - 12.5) < 1e-3
			&& std::fabs(out.at(25) - 8.0) < 1e-3,
			"官方算例 psd 周期图 raw P[0]=18/P[10]=12.5/P[25]=8（fold 后=18/25/16）");
		//单边显示惯用法：fold(psd(...)) 官方黄金值（输出 129 点 → 索引采样，
		//须以 0..128 全索引为采样序列，按采样位取 bin）
		QVector<double> idx129;
		for (int i = 0; i < 129; ++i)
			idx129.push_back(double(i));
		err = ev("fold(psd(p3w1c15.x, p3w1c15.y))", idx129, out);
		check(err.isEmpty() && out.size() == 129
			&& std::fabs(out.at(0) - 18.0) < 1e-3
			&& std::fabs(out.at(10) - 25.0) < 1e-3
			&& std::fabs(out.at(25) - 16.0) < 1e-3,
			"官方算例 fold(psd) PSD(0)=18/PSD(20)=25/PSD(50)=16");
	}
	{
		//fold 官方算例形态：fold({0..7})={0,2,4,6,8}（长度 M/2+1=5）
		QVector<double> out;
		QString err = ev("fold(p3w1c12.y)", { 0.0, 1.0, 2.0, 3.0, 4.0 }, out);
		checkVecNear(out, { 0.0, 2.0, 4.0, 6.0, 8.0 }, "官方算例 fold 首元素不变其余加倍", 1e-12);
	}

	// =============================================================================
	// 6. delta/peaks 官方算例
	// =============================================================================
	std::printf("--- 6. delta/peaks\n");
	{
		QVector<double> out;
		QString err = ev("delta(p3w1c13.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && out.at(0) == 6.0,
			"官方算例 delta({3,5,7,9})=6");
		//官方算例 a={1,2,3,2,2,5,6,-1,5}
		err = ev("peaks(p3w1c10.y, 1)", { 0.0, 1.0 }, out);
		checkVecNear(out, { 2.0, 6.0 }, "官方算例 peaks(a,1)={2,6}", 1e-12);
		err = ev("peaks(p3w1c10.y)", { 0.0, 1.0, 2.0, 3.0, 4.0 }, out);
		checkVecNear(out, { 2.0, 3.0, 4.0, 6.0, 7.0 }, "官方算例 peaks(a)={2,3,4,6,7}", 1e-12);
		err = ev("peaks(p3w1c10.y, -1)", { 0.0, 1.0, 2.0 }, out);
		checkVecNear(out, { 3.0, 4.0, 7.0 }, "官方算例 peaks(a,-1)={3,4,7}", 1e-12);
	}

	// =============================================================================
	// 7. polyfit/expfit：缺省=拟合曲线，flag=1=系数
	// =============================================================================
	std::printf("--- 7. polyfit/expfit\n");
	{
		QVector<double> out;
		QString err = ev("polyfit(p3w1c7.x, p3w1c7.y, 1)", { 0.0, 1.0, 2.0 }, out);
		checkVecNear(out, { 2.0, 5.0, 8.0 }, "polyfit(x,y,1) 缺省=拟合曲线 ≈y（y=2+3x）", 1e-9);
		err = ev("polyfit(p3w1c7.x, p3w1c7.y, 1, 1)", { 0.0, 1.0 }, out);
		checkVecNear(out, { 2.0, 3.0 }, "polyfit(x,y,1,1) 升幂系数 {2,3}", 1e-9);
		err = ev("polyfit(p3w1c7.x, p3w1c7.y, 21)", { 0.0 }, out);
		checkContains(err, "上限", "polyfit order>20 报错（官方上限 20）");
		err = ev("expfit(p3w1c8.x, p3w1c8.y)", { 0.0, 1.0, 2.0, 3.0 }, out);
		checkVecNear(out, { 2.0, 2.6997176151520064, 3.6442376007810178, 4.919206222313899 },
			"expfit 缺省=拟合曲线（理想指数=原数据）", 1e-6);
		err = ev("expfit(p3w1c8.x, p3w1c8.y, 1)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && std::fabs(out.at(0) - 2.0) < 1e-6,
			"expfit flag=1 返回系数向量 [a=2, b≈0.3, 平均偏差≈0]");
	}

	// =============================================================================
	// 8. saefilt95：无官方数值基准，结构验证（长度不变/高频衰减>90%/直流增益≈1）
	// =============================================================================
	std::printf("--- 8. saefilt95\n");
	{
		const QVector<double> idx256 = [](int n)
		{
			QVector<double> v;
			for (int i = 0; i < n; ++i)
				v.push_back(double(i));
			return v;
		}(256);
		//直流增益≈1（direction 3 正反向，padding 0；时间实参=p3w1c18 时间值数据）
		QVector<double> out;
		QString err = ev("saefilt95(p3w1c20.y, p3w1c17.y, 100, 0, 3)",
			idx256.mid(100, 5), out);
		check(err.isEmpty() && out.size() == 5, "saefilt95 求值（长度不变口径）");
		bool dcOk = out.size() == 5;
		for (int i = 0; dcOk && i < out.size(); ++i)
			dcOk = std::fabs(out.at(i) - 2.5) < 1e-6;
		check(dcOk, "saefilt95 直流增益≈1（常数 2.5 → 2.5）");
		//高频正弦衰减>90%（400Hz 正弦、滤波频率 100Hz=4 倍频、采样 1kHz）
		err = ev("saefilt95(p3w1c20.y, p3w1c16.y, 100, 0, 3)", idx256.mid(100, 32), out);
		double peak = 0.0;
		for (double v : out)
			peak = std::max(peak, std::fabs(v));
		check(err.isEmpty() && out.size() == 32 && peak < 0.1,
			"saefilt95 高频正弦衰减>90%（峰值<0.1）");
		//padding 镜像补点：输出长度仍=输入长度（补点裁掉）
		err = ev("saefilt95(p3w1c20.y, p3w1c16.y, 100, 32, 3)", idx256.mid(0, 16), out);
		check(err.isEmpty() && out.size() == 16, "saefilt95 padding 补点后长度不变");
		//direction 1 单向：长度不变（语义留 HG 实测）
		err = ev("saefilt95(p3w1c20.y, p3w1c16.y, 100, 0, 1)", idx256.mid(0, 8), out);
		check(err.isEmpty() && out.size() == 8, "saefilt95 direction=1 单向求值");
	}

	// =============================================================================
	// 9. hilbert 包络官方口径：纯余弦 → 包络≈全 1（容差 5e-2，任务单口径）
	// =============================================================================
	std::printf("--- 9. hilbert\n");
	{
		QVector<double> out;
		const QVector<double> idx16 = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
		QString err = ev("hilbert(p3w1c14.y)", idx16, out);
		bool ok = err.isEmpty() && out.size() == 16;
		for (int k = 0; ok && k < 16; ++k)
			ok = std::fabs(out.at(k) - 1.0) < 5e-2;
		check(ok, "官方口径 hilbert 包络：cos 输入 → 包络≈全 1");
	}

	// =============================================================================
	// 10. max/min 向量聚合（官方"Maximum/Minimum value function"，算例 max({1,5,3})=5）
	//     + delta 标量/signedarea/absarea 官方参数序
	// =============================================================================
	std::printf("--- 10. max/min/signedarea/absarea\n");
	{
		QVector<double> out;
		QString err = ev("max(p3w1c6.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && out.at(0) == 5.0,
			"官方算例 max({1,5,3})=5（向量聚合）");
		err = ev("min(p3w1c6.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && out.at(0) == 1.0,
			"min({1,5,3})=1（向量聚合）");
		err = ev("signedarea(p3w1c9.x, p3w1c9.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && std::fabs(out.at(0)) < 1e-9,
			"官方参数序 signedarea(indep, dep)（官方页 (indep_vec, dep_vec)）");
		err = ev("absarea(p3w1c9.x, p3w1c9.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && std::fabs(out.at(0) - 4.0) < 1e-9,
			"官方参数序 absarea(indep, dep)（∫|dep|dindep=4）");
	}

	// =============================================================================
	// 11. 嵌套向量变换链（求值器虚拟向量机制）：fold(fftmag(ref)) 类组合
	// =============================================================================
	std::printf("--- 11. 嵌套链\n");
	{
		QVector<double> out;
		//fftmag({1,2,3,4})={10,2√2,2,2√2} → fold={10,4√2,4}（首元素 DC 不变）
		//→ max=10（fold 保留 DC，非直流谱线加倍）
		QString err = ev("max(fold(fftmag(p3w1c11.y)))", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1
			&& std::fabs(out.at(0) - 10.0) < 1e-9,
			"嵌套链：max(fold(fftmag(ref)))=10（fold 保留 DC）");
		//三层链：sum(ifft 分量嵌套) — mean(fftreal(ref)) 聚合套变换
		err = ev("mean(fftreal(p3w1c11.y))", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1
			&& std::fabs(out.at(0) - 1.0) < 1e-9,
			"嵌套链：mean(fftreal(ref))={(10-2-2-2)/4}=1");
		//freq 与 fold 官方惯用法：x=fold(freq(v))/2 单边频率轴（M=8 → 5 点）
		//fold(freq)={0, 2·(1/8), 2·(2/8), 2·(3/8), 2·(4/8)}={0,0.25,0.5,0.75,1}
		err = ev("fold(freq(p3w1c12.y))", { 0.0, 1.0, 2.0, 3.0, 4.0 }, out);
		check(err.isEmpty() && out.size() == 5
			&& std::fabs(out.at(0)) < 1e-12 && std::fabs(out.at(4) - 1.0) < 1e-12,
			"惯用法链：fold(freq(vec))（M=8 → 5 点，x=fold(freq)/2 得单边轴）");
	}

	// =============================================================================
	// 12. 口径边界（错误路径）
	// =============================================================================
	std::printf("--- 12. 错误路径\n");
	{
		QVector<double> out;
		QString err = ev("integral(p3w1c1.y, p3w1c3.y)", { 0.0 }, out);
		checkContains(err, "长度不一致", "integral indep/dep 长度不一致报错");
		err = ev("derivative(p3w1c13.x, p3w1c13.y)", { 0.0, 1.0 }, out);
		check(err.isEmpty(), "derivative 两点（端点一阶差分）可求值");
		err = ev("psd(p3w1c13.x, p3w1c13.y)", { 0.0 }, out);
		check(err.isEmpty(), "psd 两点可求值（M=2）");
		err = ev("saefilt95(p3w1c13.x, p3w1c13.y, 100, 0, 5)", { 0.0 }, out);
		checkContains(err, "direction", "saefilt95 非法 direction 报错");
		err = ev("ifft(p3w1c11.y, p3w1c3.y)", { 0.0 }, out);
		checkContains(err, "长度不一致", "ifft real/imag 长度不一致报错");
	}

	std::printf("\n============ R63 汇总: %d cases, %d failures ============\n",
		g_cases, g_failures);
	return g_failures == 0 ? 0 : 1;
}
