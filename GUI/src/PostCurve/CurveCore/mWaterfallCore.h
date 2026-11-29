#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 三维瀑布图 FFT 切片核心（CurveCore，纯逻辑无 GUI 依赖，R54/T54-1）
//
// 三维瀑布图工具页（mWaterfall3DPage）"从 XY 曲线 FFT 建瀑布"的算法单一实现：
// 输入两条 2D XY 曲线（响应 Response+输入 Input）与面板参数，输出网格瀑布
// {xs 列轴, ys 行轴, zs 行主序}+Summary，供页面接线落盘（set3DSeriesData
// plot3dType=0，rows=切片行数/cols=谱列数）；无 GUI 依赖，可离屏单测
// （workspace tools/waterfalltest，mPointSeekCore/mSectionQueryCore 同款纪律）。
//
// 语义对齐 HyperGraph 2024 Waterfall 面板（需求
// 20261118-R54-三维瀑布图工具页从XY曲线FFT建瀑布.md；20261118 用户拍板
// "教程三场景"——仅「频率」与「阶次(缩放)」两谱类型翻活，阶次重采样响应/
// 变步长 DFT 置灰占位不进本核心）：
//   - 谱类型：0 频率（X 轴=频率）/1 阶次(缩放)（每切片谱横值=f/f_input(t 切
//     片中心)，线性重采样到统一阶次轴 [FromX..ToX]——默认全范围=[0,最大阶次]，
//     列数=采样长度/2+1；最大阶次=Nyquist 频率/max(f_input)）。
//   - 切片坐标（行 Y 轴）：0 时间=切片中心时间；1 输入幅值=输入曲线在切片
//     中心时间的插值原值（原单位值作行 Y 轴，RPM 勾选不改变行 Y 值）。
//   - 切片（响应恒按时间切）：数量 N=等跨度布于 Y 窗 [FromY..ToY]（默认全
//     范围=响应 X 全界）；步长 s=自窗起点按 s 步进，窗口越过窗尾/数据尾即止
//     （剩余样本不足一切片长度不再产出）。每切片取采样长度 sampleSize 点。
//   - 均匀化：响应 X 非均匀（相邻步长偏离中位步长 >1e-6 相对容差）先线性
//     重采样到均匀网格（分辨率=中位步长，Summary.dt 留痕）；X 含非有限点
//     的点剔除（无时间定位语义），Y 非有限点保留（断口口径，落窗即毒化整
//     行）。X 非严格递增 → 拒绝（线性插值无意义）。
//   - 谱定义（单边，k=0..K-1，K=采样长度/2+1；DC 与 Nyquist 不加倍）：
//     幅值谱=2|Xw[k]|/Σw（相干增益修正，单位幅值整周期余弦恢复≈1）；
//     功率谱密度 PSD=2|Xw[k]|²/(fs·N·NW)，NW=Σw²/N（全频带积分≈信号均方
//     值——Parseval 口径）；自谱=2|Xw[k]|²/Σw²（与 PSD 同族归一，恒=
//     PSD×fs；对幅值谱 Peak² 之比=(Σw)²/(2Σw²) 随窗变化，矩形窗=N/2——
//     「RMS 幅值平方」仅幅值保真归一 2|Xw|²/(Σw)² 成立，离屏套件 D2/D3
//     按同族口径断言）。
//     计权（作用于最终谱值）：无(None)=原值/DB=20log10(v)/DBA/DBC=先
//     mCurveWeighting A/C 线性增益（IEC 60651/61672）再 20log10；v≤0 dB 无
//     意义 → NaN（断口口径，R40 ±inf→NaN 先例）。
//   - 窗函数（对称式 n-1 分母，与 mCurveMathFunctions 频谱目录既有窗系数同
//     式）：0 矩形/1 汉窗(Hanning)/2 汉明(Hamming)/3 韦尔奇(Welch)/4 布莱克
//     曼(Blackman)；凯撒/帕曾需额外参数不提供（需求口径）。
//   - 非有限毒化：切片窗内任一 Y 非有限（或阶次型 f_input 无效）→ 该切片
//     整行 NaN（行照常产出保网格形状，断口可见），Summary.skippedSlices
//     计数；全部切片无效 → 拒绝（无有效内容不落盘）。
//   - From/To 口径：Y 侧=切片采样窗（FromY/ToY 限制切片布设范围）；X 侧=
//     谱轴（频率型=裁剪输出列[FromX..ToX] 之外的频率格；阶次型=重采样目标
//     轴定义域）。非法（NaN/相等/颠倒——颠倒自动归正）→ 全范围默认。
//   - sampleSize 口径：须为 2 的幂（8..65536）——自研基-2 FFT（mCurveMath-
//     Functions 的 fftRadix2 位于匿名命名空间不可跨译码单元消费，本核心内
//     网同式实现，零新第三方依赖）；切片窗点数不足（响应有效点 < 采样长度）
//     → 拒绝；窗口裁尾不补零（诚实口径，步长模式尾窗不足即止）。
// 精度约定：算法全程 double 域（qIsFinite，不做 float 收缩）；消费方（模型
//   series 数据/Summary 'g',6 格式化）同为 double 口径。
// =============================================================================

#include "../PostCurveGlobal.h"

//QT
#include <QVector>
#include <QString>

namespace PostCurve
{
	//瀑布计算输入（页面对照 HG Waterfall 面板收集；全部值语义无 GUI 类型）
	struct POSTCURVE_EXPORT mWaterfallInput
	{
		//谱类型/切片坐标档位（常量即枚举值，页面 combo 下标直传）
		static constexpr int kSpecFrequency = 0;   //频率（Frequency）
		static constexpr int kSpecOrder = 1;       //阶次(缩放)（Order scaled）
		static constexpr int kAxisTime = 0;        //切片坐标=时间
		static constexpr int kAxisInput = 1;       //切片坐标=输入幅值

		int specType = kSpecFrequency;   //谱类型：0 频率 / 1 阶次(缩放)
		int sliceAxis = kAxisTime;       //切片坐标（行 Y 轴）：0 时间 / 1 输入幅值

		QVector<double> respX;           //响应曲线 X（时间历史，须严格递增）
		QVector<double> respY;           //响应曲线 Y（等长；非有限点=断口毒化源）
		QVector<double> inpX;            //输入曲线 X（阶次型/输入幅值坐标必需）
		QVector<double> inpY;            //输入曲线 Y（转速/幅值原单位值）
		bool inputIsRPM = false;         //输入矢量为每分钟转数（内部 /60 化 Hz 参与
		                                 //阶次归一；行 Y 值仍取原单位插值原值）

		bool useSliceCount = true;       //切片模式：true=切片数量 N / false=切片步长 s
		int sliceCount = 12;             //切片数量 N（useSliceCount=true 消费）
		double sliceStep = 0.01;         //切片步长 s，时间单位（useSliceCount=false 消费）

		int sampleSize = 64;             //采样长度（2 的幂 8..65536）
		int windowType = 1;              //窗函数：0 矩形/1 汉窗/2 汉明/3 韦尔奇/4 布莱克曼
		int ampType = 0;                 //幅值类型：0 幅值谱 / 1 功率谱密度 / 2 自谱
		int ampScale = 0;                //频率计权：0 无(None) / 1 DBA / 2 DBC / 3 dB

		double fromY = 0.0;              //切片窗下限（时间；非有限/空窗=全范围）
		double toY = 0.0;                //切片窗上限（页面对默认全范围填数据界）
		double fromX = 0.0;              //谱轴下限（频率/阶次；非有限/空轴=全范围）
		double toX = 0.0;                //谱轴上限
	};

	//瀑布计算摘要（页面「展示全部功能」Summary 只读行回填）
	struct POSTCURVE_EXPORT mWaterfallSummary
	{
		double df = 0.0;             //频率分辨率 Δf=fs/采样长度（Hz）
		double fNyquist = 0.0;       //Nyquist 频率=fs/2（Hz）
		double maxOrder = 0.0;       //最大阶次=Nyquist/max(f_input)（阶次型；频率型恒 0）
		int nPoints = 0;             //响应点数（分析网格长度；均匀输入=曲线点数）
		double dt = 0.0;             //时间增量 Δt（均匀网格步长=中位步长，秒）
		int skippedSlices = 0;       //无效切片数（整行 NaN 断口：窗含非有限点/阶次
		                             //型 f_input 无效；行照常产出保网格形状）
	};

	//瀑布计算结果：rows×cols 网格，zs 行主序 zs[r*cols+c]（行=切片，列=谱格；
	//mDefine3DCurveDlg 装配注释为准的张量网格口径）
	struct POSTCURVE_EXPORT mWaterfallResult
	{
		int rows = 0;                //行数=切片数
		int cols = 0;                //列数=谱格数（采样长度/2+1 经裁剪/轴定义）
		QVector<double> xs;          //列轴（频率 Hz / 阶次），长度=cols
		QVector<double> ys;          //行轴（切片中心时间 / 输入幅值原值），长度=rows
		QVector<double> zs;          //高度网格（行主序，长度=rows*cols；无效行全 NaN）
		mWaterfallSummary summary;   //摘要（「展示全部功能」只读行）
		QString err;                 //失败原因（中文可读；成功为空）
	};

	class POSTCURVE_EXPORT mWaterfallCore
	{
	public:
		//主入口：按输入参数计算网格瀑布。非法参数（响应不足/采样长度非法/
		//切片参数非法/必需输入曲线缺失/裁剪后无输出列/全部切片无效）返回
		//false 且 result.err 带中文原因（result 其余字段不保证）；成功返回
		//true、err 清空
		static bool computeWaterfall(const mWaterfallInput& input, mWaterfallResult& result);

		//窗系数表（对称式 n-1 分母，与 mCurveMathFunctions 频谱目录既有窗系数
		//同式；windowType 越界按矩形兜底）。离屏断言与潜在复用共用
		static QVector<double> windowCoefficients(int windowType, int n);

	private:
		mWaterfallCore() = delete;   //静态工具类，不可实例化（mPointSeekCore 同款）
	};
}
