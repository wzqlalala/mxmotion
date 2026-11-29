# -*- coding: utf-8 -*-
"""
qa_reference.py -- QA 独立黄金值参考计算（仅 Python 标准库）

与被测 C++ 实现完全独立：本脚本只使用教科书公式 + math/cmath/statistics/fractions。
输出格式化数值供誊入 qa_mCurveMath.cpp（各段注明公式依据）。

运行: python qa_reference.py

R63（20261120）注：Templex 语义对齐后本脚本的下列段为旧口径存档，已不再对应
qa_mCurveMath.cpp 现行断言，誊值前须按新口径复算——
  integral（累积梯形向量，首点 0）/ delta（标量 y[-1]-y[0]）/ peaks（极值点索引向量）/
  fold（首元素不变其余加倍，长度 M/2+1）/ fft 族（全长双边谱缺省不除 N）/
  ifft(idft)（双参全长谱逆变换实部）/ dft 族（全长 N 点不归一）/
  psd（双参周期图 P=|FFT|²·Δt/N）/ coherence（四参块平均全长）/
  polyfit（缺省=拟合曲线，flag=1=系数）/ max/min（单参向量聚合）/ cint（0.5 远离零）。
未列函数（统计/插值/FRF/分块/psd5/asdcal/batch/irfilter/saefilter/窗函数等）口径未变。
"""

import math
import cmath
import statistics
from fractions import Fraction

def p(title, *vals):
    """按 17 位有效数字打印（与 QString::number(v,'g',17) / C++ double 字面量对齐）"""
    print(f"--- {title}")
    for name, v in vals:
        print(f"    {name} = {repr(float(v))}")

def pvec(title, name, vec):
    print(f"--- {title}")
    print(f"    {name} = {{")
    for v in vec:
        print(f"        {repr(float(v))},")
    print(f"    }};  // len={len(vec)}")

# =============================================================================
# 1. 标量三角/双曲/指数对数/取整/角度转换（math 直接求值）
# =============================================================================
print("=" * 70)
print("1. 标量函数黄金值")
print("=" * 70)
p("三角", ("sin(0.5)", math.sin(0.5)), ("cos(0.5)", math.cos(0.5)),
  ("tan(0.25)", math.tan(0.25)), ("asin(0.3)", math.asin(0.3)),
  ("acos(0.3)", math.acos(0.3)), ("atan(0.3)", math.atan(0.3)),
  ("atan2(-1,-1)", math.atan2(-1.0, -1.0)), ("atan2(1,2)", math.atan2(1.0, 2.0)))
p("双曲", ("sinh(0.8)", math.sinh(0.8)), ("cosh(0.8)", math.cosh(0.8)),
  ("tanh(0.8)", math.tanh(0.8)), ("asinh(1.2)", math.asinh(1.2)),
  ("acosh(2.5)", math.acosh(2.5)), ("atanh(0.4)", math.atanh(0.4)))
p("指数对数", ("exp(1.5)", math.exp(1.5)), ("ln(7.5)", math.log(7.5)),
  ("log10(250)", math.log10(250.0)), ("log2(10)", math.log2(10.0)),
  ("sqrt(2)", math.sqrt(2.0)), ("e^2", math.exp(2.0)))
p("取整", ("cint(-2.7)", float(math.trunc(-2.7))), ("int(-2.7)", float(math.floor(-2.7))),
  ("floor(3.9)", math.floor(3.9) * 1.0), ("ceil(3.1)", math.ceil(3.1) * 1.0),
  # round 新实现 = floor(x) 后按余数 x-floor(x) 与 0.5 比较（.5 向 +∞ 进），
  # 等价于以下各非整半值（已消除 x+0.5 的浮点吞没）
  ("round(2.6)", 3.0), ("round(-2.6)", -3.0), ("round(2.4)", 2.0))
p("角度", ("dtor(30)", 30.0 * math.pi / 180.0), ("rtod(2.5)", 2.5 * 180.0 / math.pi),
  ("deg2rad(45)", 45.0 * math.pi / 180.0), ("rad2deg(1.2)", 1.2 * 180.0 / math.pi))
p("常量", ("pi", math.pi), ("e", math.e))

# =============================================================================
# 2. 统计聚合（statistics 模块 / 手算矩）
#    mean=Σx/n; median=中位; rms=sqrt(Σx²/n); variance=Σ(x-mean)²/n（总体除 n）;
#    skewness g1=m3/m2^1.5（矩比式）; avgdev=Σ|x-mean|/n
# =============================================================================
print("=" * 70)
print("2. 统计聚合黄金值")
print("=" * 70)
t3 = [1.0, 2.0, 3.0]
D16 = [3.0, 1.0, 4.0, 1.0, 5.0, 9.0, 2.0, 6.0, 5.0, 3.0, 5.0, 8.0, 9.0, 7.0, 9.0, 3.0]  # 16 点（pi 数字）
PK7 = [0.0, 1.0, 0.5, 2.0, 1.0, 3.0, 2.5]  # peaks 测试向量

def stats(vec, tag):
    n = len(vec)
    mean = sum(vec) / n
    m2 = sum((v - mean) ** 2 for v in vec) / n
    m3 = sum((v - mean) ** 3 for v in vec) / n
    p(f"统计[{tag}] n={n}",
      (f"mean", statistics.fmean(vec)),
      (f"median", statistics.median(vec)),
      (f"rms", math.sqrt(sum(v * v for v in vec) / n)),
      (f"sum", math.fsum(vec)),
      (f"variance(总体)", statistics.pvariance(vec)),
      (f"skewness g1=m3/m2^1.5", m3 / m2 ** 1.5),
      (f"avgdev", sum(abs(v - mean) for v in vec) / n))

stats(t3, "{1,2,3}")
stats(D16, "pi数字16点")
stats(PK7, "PK7")

# =============================================================================
# 3. trapz 积分 / Pearson 相关 / centroid / absarea / signedarea
#    trapz(y,x)=Σ (x[i]-x[i-1])·(y[i]+y[i-1])/2
#    correl = Σda·db / sqrt(Σda²·Σdb²)
#    centroid = trapz(x·y, x) / trapz(y, x)
# =============================================================================
print("=" * 70)
print("3. 积分/相关黄金值")
print("=" * 70)

def trapz(y, x):
    return sum((x[i] - x[i - 1]) * (y[i] + y[i - 1]) * 0.5 for i in range(1, len(y)))

def pearson(a, b):
    n = len(a)
    ma, mb = sum(a) / n, sum(b) / n
    da = [v - ma for v in a]
    db = [v - mb for v in b]
    return sum(x * y for x, y in zip(da, db)) / math.sqrt(sum(v * v for v in da) * sum(v * v for v in db))

p("trapz y={1,2,3} x={0,1,3}", ("integral", trapz([1, 2, 3], [0, 1, 3])))
p("trapz y={1,2,3} x={0,1,2}", ("integral", trapz([1, 2, 3], [0, 1, 2])))
p("trapz y={-1,2,-3} x={0,1,2}",
  ("signedarea", trapz([-1, 2, -3], [0, 1, 2])),
  ("absarea", trapz([1, 2, 3], [0, 1, 2])))
cy, cx = [1.0, 2.0, 3.0], [0.0, 1.0, 2.0]
den = trapz(cy, cx)
num = trapz([x * y for x, y in zip(cx, cy)], cx)
p("centroid y={1,2,3} x={0,1,2}", ("centroid", num / den))
SIN16 = [100.0 * math.sin(2.0 * math.pi * k / 16.0) for k in range(16)]
X16 = [float(k) for k in range(16)]
p("trapz 正弦16点(整周期≈0)", ("integral(SIN16)", trapz(SIN16, X16)))
p("absarea 正弦16点", ("absarea(SIN16)", trapz([abs(v) for v in SIN16], X16)))
p("correl pi数字 vs 正弦16", ("correl", pearson(D16, SIN16)))
p("correl pi数字 自相关", ("correl", pearson(D16, D16)))

# =============================================================================
# 4. DFT 黄金值（O(n²) 直接求和, cmath）
#    X[k] = Σ_t x[t]·exp(-2πi·k·t/N)
#    单边谱长度 m=N/2+1；幅值=2|X[k]|/N（DC 与 Nyquist 不加倍）；相位=atan2(Im,Re)（未缩放谱）
#    ifft(mag): 零相位重构，spec[0]=mag0·N, spec[k]=mag[k]·N/2（共轭对称补齐），IDFT 取实部
#    hilbert: 正频率加倍/负频率置零（DC/Nyquist 不动），IDFT 取虚部
# =============================================================================
print("=" * 70)
print("4. DFT/DSP 黄金值（16 点正弦 100·sin(2πk/16)）")
print("=" * 70)

def dft(x):
    N = len(x)
    return [sum(x[t] * cmath.exp(-2j * math.pi * k * t / N) for t in range(N)) for k in range(N)]

def idft(X):
    N = len(X)
    return [sum(X[k] * cmath.exp(2j * math.pi * k * t / N) / N for k in range(N)) for t in range(N)]

spec = dft(SIN16)
N = 16
m = N // 2 + 1
mag = []
for k in range(m):
    scale = (1.0 / N) if (k == 0 or k == N - k) else (2.0 / N)
    mag.append(abs(spec[k]) * scale)
reS = [spec[k].real * ((1.0 / N) if (k == 0 or k == N - k) else (2.0 / N)) for k in range(m)]
imS = [spec[k].imag * ((1.0 / N) if (k == 0 or k == N - k) else (2.0 / N)) for k in range(m)]
phS = [math.atan2(spec[k].imag, spec[k].real) for k in range(m)]
pvec("fftmag 9 谱线", "fftmag", mag)
pvec("fftreal 9 谱线", "fftreal", reS)
pvec("fftimag 9 谱线", "fftimag", imS)
pvec("fftphase 9 谱线", "fftphase", phS)

# ifft（零相位重构）：mag -> spec（共轭对称）-> IDFT 实部
specR = [complex(0.0, 0.0)] * N
specR[0] = complex(mag[0] * N, 0)
for k in range(1, m):
    v = mag[k] * ((N * 1.0) if (k == N - k) else (N / 2.0))
    specR[k] = complex(v, 0)
    if k != N - k:
        specR[N - k] = complex(v, 0)
td = idft(specR)
pvec("ifft 重构（=100·cos(2πk/16)）", "ifft", [v.real for v in td])

# hilbert：X_a[0]、X_a[Nyquist] 不变；0<k<N/2 加倍；k>N/2 置零；IDFT 取虚部
specH = list(spec)
for k in range(1, N):
    if k < N - k:
        specH[k] = specH[k] * 2.0
    elif k > N - k:
        specH[k] = complex(0.0, 0.0)
tdH = idft(specH)
pvec("hilbert 正交分量（=-100·cos(2πk/16)）", "hilbert", [v.imag for v in tdH])

# fcorr/dcorr 交叉验证：a={1,2,3,4}, b={0,1,0,0}
# 文档式: c[lag] = Σ_t a[t]·b[(t+lag) mod n]
a4 = [1.0, 2.0, 3.0, 4.0]
b4 = [0.0, 1.0, 0.0, 0.0]
n4 = 4
direct = [sum(a4[t] * b4[(t + lag) % n4] for t in range(n4)) for lag in range(n4)]
reversed_lag = [sum(a4[t] * b4[(t - lag) % n4] for t in range(n4)) for lag in range(n4)]
# FFT 路径理论值: IDFT(A·conj(B))
A = dft(a4)
B = dft(b4)
fft_path = [v.real for v in idft([A[k] * B[k].conjugate() for k in range(n4)])]
pvec("dcorr/fcorr 文档式 (lag=+k)", "corr_doc", direct)
pvec("FFT路径理论值 IDFT(A·conj(B)) (lag=-k)", "corr_fft", fft_path)
pvec("手算反方向 Σ a[t]·b[(t-lag)]", "corr_rev", reversed_lag)
print("    => fcorr(FFT) 若不等于文档式 direct 则实现与文档不一致")

# =============================================================================
# 5. PSD（Welch 公式复算）与 coherence（实现式复算）
#    psd: K=4 段（n/k<8 时减段）、段长 L=n/K、Hann(对称, 分母 L-1)、u=Σw²；
#         out[k] = (1/K)·Σ_seg |FFT(w·seg)[k]|²·(1/u 或 2/u)，fs=1 不再归一
#    coherence(按实现式): sxy=Σ|Fa·conj(Fb)|, sxx=Σ|Fa|, syy=Σ|Fb|, coh=sxy²/(sxx·syy)，截断到 1
# =============================================================================
print("=" * 70)
print("5. PSD / coherence 黄金值")
print("=" * 70)

def welch_params(n):
    K = 4
    while K > 1 and n // K < 8:
        K -= 1
    return K, n // K

CO32 = [10.0 * math.cos(2.0 * math.pi * t / 8.0) for t in range(32)]
K, L = welch_params(32)
w = [0.5 * (1.0 - math.cos(2.0 * math.pi * i / (L - 1))) for i in range(L)]
u = sum(v * v for v in w)
mm = L // 2 + 1
acc = [0.0] * mm
for s in range(K):
    seg = [CO32[s * L + i] * w[i] for i in range(L)]
    fs = dft(seg)
    for k in range(mm):
        edge = (k == 0 or k == L - k)
        acc[k] += (fs[k].real ** 2 + fs[k].imag ** 2) * ((1.0 / u) if edge else (2.0 / u))
psd = [v / K for v in acc]
print(f"    (n=32: K={K}, L={L}, m={mm}, u={repr(u)})")
pvec("psd(10·cos(2πt/8), 32点)", "psd", psd)

CH_A = [math.sin(0.7 * t) for t in range(40)]
CH_B = [2.0 * math.cos(1.3 * t) + 1.0 for t in range(40)]
Kc, Lc = welch_params(40)
mc = Lc // 2 + 1
# 标准 H1 相干（修复后公式，与 psd 同一 welchSegments/L 约定）：
#   每段两路均加 Hann 窗（对称, 分母 L-1）；Sxy = Σ_seg conj(Fa)·Fb（复数累加）；
#   coh² = |Sxy|²/(Σ|Fa|²·Σ|Fb|²)（K 因子在比值中消去）；den>0 时 min(1.0) 保险
wc = [0.5 * (1.0 - math.cos(2.0 * math.pi * i / (Lc - 1))) for i in range(Lc)]
sxy = [0j] * mc
sxx = [0.0] * mc
syy = [0.0] * mc
for s in range(Kc):
    fa = dft([CH_A[s * Lc + i] * wc[i] for i in range(Lc)])
    fb = dft([CH_B[s * Lc + i] * wc[i] for i in range(Lc)])
    for k in range(mc):
        sxy[k] += fa[k].conjugate() * fb[k]
        sxx[k] += abs(fa[k]) ** 2
        syy[k] += abs(fb[k]) ** 2
coh = [min(1.0, abs(sxy[k]) ** 2 / (sxx[k] * syy[k])) if sxx[k] * syy[k] > 0 else 0.0
       for k in range(mc)]
print(f"    (n=40: K={Kc}, L={Lc}, m={mc})")
pvec("coherence(A,B) 标准 H1（复算）", "coherence", coh)

# =============================================================================
# 6. 窗函数黄金值（n=8；对称定义，分母 n-1）
#    blackman: 0.42-0.5cos(2πk/(n-1))+0.08cos(4πk/(n-1))
#    hamming:  0.54-0.46cos(2πk/(n-1))
#    hanning:  0.5(1-cos(2πk/(n-1)))
#    kaiser:   I0(β·sqrt(1-r²))/I0(β), r=2k/(n-1)-1, I0 为第一类修正贝塞尔（级数）
#    parzen:   d=|k-(n-1)/2|/((n-1)/2); d<=0.5: 1-6d²+6d³; else 2(1-d)³
#    welch:    r=(k-(n-1)/2)/((n-1)/2); 1-r²
# =============================================================================
print("=" * 70)
print("6. 窗函数黄金值 (n=8)")
print("=" * 70)

def bessel_i0(x):
    s, term = 1.0, 1.0
    for k in range(1, 200):
        term *= (x * x / 4.0) / (k * k)
        s += term
        if term < 1e-18 * s:
            break
    return s

nw = 8
bm = [0.42 - 0.5 * math.cos(2 * math.pi * k / (nw - 1)) + 0.08 * math.cos(4 * math.pi * k / (nw - 1)) for k in range(nw)]
hm = [0.54 - 0.46 * math.cos(2 * math.pi * k / (nw - 1)) for k in range(nw)]
hn = [0.5 * (1.0 - math.cos(2 * math.pi * k / (nw - 1))) for k in range(nw)]
ks = [bessel_i0(2.0 * math.sqrt(max(0.0, 1.0 - (2.0 * k / (nw - 1) - 1.0) ** 2))) / bessel_i0(2.0) for k in range(nw)]
half = (nw - 1) / 2.0
pz = []
for k in range(nw):
    d = abs(k - half) / half
    pz.append(1.0 - 6 * d * d + 6 * d ** 3 if d <= 0.5 else 2.0 * (1.0 - d) ** 3)
wl = [1.0 - ((k - half) / half) ** 2 for k in range(nw)]
pvec("blackman(8)", "blackman", bm)
pvec("hamming(8)", "hamming", hm)
pvec("hanning(8)", "hanning", hn)
pvec("kaiser(8, 2)", "kaiser", ks)
pvec("parzen(8)", "parzen", pz)
pvec("welch(8)", "welch", wl)
p("窗边界", ("blackman(1)", 1.0), ("hamming(2)[0]", 0.54 - 0.46 * math.cos(0.0)),
  ("kaiser(4,0)[k]", 1.0), ("I0(2)", bessel_i0(2.0)))

# =============================================================================
# 7. polyfit 二次精确拟合 / polyroots / spline 三点三弯矩 / akima 手算
# =============================================================================
print("=" * 70)
print("7. 拟合/求根/插值黄金值")
print("=" * 70)

# polyfit(x={0,1,2}, y={-1,0,3}, 2)：精确过 y=x²-1，法方程 A^T A c = A^T y（fractions 精确解）
px, py = [Fraction(0), Fraction(1), Fraction(2)], [Fraction(-1), Fraction(0), Fraction(3)]
deg = 2
ata = [[sum((x ** (r + c)) for x in px) for c in range(deg + 1)] for r in range(deg + 1)]
aty = [sum((x ** r) * y for x, y in zip(px, py)) for r in range(deg + 1)]
# 高斯消元（fractions 精确）
import copy
M = [row[:] + [aty[i]] for i, row in enumerate(ata)]
for col in range(deg + 1):
    piv = next(r for r in range(col, deg + 1) if M[r][col] != 0)
    M[col], M[piv] = M[piv], M[col]
    for r in range(deg + 1):
        if r != col and M[r][col] != 0:
            f = M[r][col] / M[col][col]
            M[r] = [a - f * b for a, b in zip(M[r], M[col])]
coef = [M[r][deg + 1] / M[r][r] for r in range(deg + 1)]
print("--- polyfit(x={0,1,2}, y={-1,0,3}, 2) 升幂系数（精确解）")
print(f"    c0={float(coef[0])!r} c1={float(coef[1])!r} c2={float(coef[2])!r}")

# polyroots x²-1：根 ±1（解析）；x²+1：根 ±i
print("--- polyroots: x²-1 -> 实部 {±1}, 虚部 {0}; x²+1 -> 实部 {0}, 虚部 {±1}")

# 自然三次样条（三弯矩/三对角）：d2[0]=d2[n-1]=0
# 内点方程: h[i-1]·d2[i-1] + 2(h[i-1]+h[i])·d2[i] + h[i]·d2[i+1]
#          = 6[(y[i+1]-y[i])/h[i] - (y[i]-y[i-1])/h[i-1]]
def natural_spline_d2(x, y):
    n = len(x)
    d2 = [0.0] * n
    # 解 (n-2)×(n-2) 三对角
    ns = n - 2
    if ns <= 0:
        return d2
    low = [0.0] * ns
    dia = [0.0] * ns
    upp = [0.0] * ns
    rhs = [0.0] * ns
    for i in range(1, n - 1):
        j = i - 1
        h0 = x[i] - x[i - 1]
        h1 = x[i + 1] - x[i]
        low[j] = h0
        dia[j] = 2.0 * (h0 + h1)
        upp[j] = h1
        rhs[j] = 6.0 * ((y[i + 1] - y[i]) / h1 - (y[i] - y[i - 1]) / h0)
    # 追赶法
    for j in range(1, ns):
        f = low[j] / dia[j - 1]
        dia[j] -= f * upp[j - 1]
        rhs[j] -= f * rhs[j - 1]
    d2[ns] = rhs[ns - 1] / dia[ns - 1]  # d2[n-2]
    for j in range(ns - 2, -1, -1):
        d2[j + 1] = (rhs[j] - upp[j] * d2[j + 2]) / dia[j]
    return d2

def spline_eval(x, y, d2, q):
    n = len(x)
    if n == 1 or q <= x[0]:
        return y[0]
    if q >= x[-1]:
        return y[-1]
    lo, hi = 0, n - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if x[mid] > q:
            hi = mid
        else:
            lo = mid
    h = x[hi] - x[lo]
    a = (x[hi] - q) / h
    b = (q - x[lo]) / h
    return a * y[lo] + b * y[hi] + ((a ** 3 - a) * d2[lo] + (b ** 3 - b) * d2[hi]) * (h * h) / 6.0

sp_x, sp_y = [0.0, 1.0, 2.0], [0.0, 1.0, 0.0]
d2 = natural_spline_d2(sp_x, sp_y)
print("--- spline x={0,1,2} y={0,1,0}")
print(f"    d2 = [{repr(d2[0])!r}, {repr(d2[1])!r}, {repr(d2[2])!r}]")
p("spline 值", ("S(0.5)", spline_eval(sp_x, sp_y, d2, 0.5)),
  ("S(0)", spline_eval(sp_x, sp_y, d2, 0.0)),
  ("S(1)", spline_eval(sp_x, sp_y, d2, 1.0)),
  ("S(2)", spline_eval(sp_x, sp_y, d2, 2.0)))
lin_x, lin_y = [0.0, 1.0, 2.0], [1.0, 2.0, 3.0]
print("--- 线性数据 spline/lininterp/curvesync 单点")
p("线性插值", ("S(0.5)", spline_eval(lin_x, lin_y, natural_spline_d2(lin_x, lin_y), 0.5)),
  ("lin(0.5)", lin_y[0] + (lin_y[1] - lin_y[0]) * (0.5 - 0.0) / 1.0),
  ("lin(1.5)", lin_y[1] + (lin_y[2] - lin_y[1]) * 0.5),
  ("curvesync(0.5)", lin_y[0] + (lin_y[1] - lin_y[0]) * 0.5),
  ("curvesync(1.5)", lin_y[1] + (lin_y[2] - lin_y[1]) * 0.5))

# Akima 手算: x={0,1,2,3,4}, y={0,1,0,1,0}
# s[i]=(y[i+1]-y[i])/(x[i+1]-x[i]); 端点斜率线性外推;
# m[i]=(w1·s[i-1]+w2·s[i])/(w1+w2), w1=|s[i+1]-s[i]|, w2=|s[i-1]-s[i-2]|（w1+w2=0 时取均值）
# 区间 i 上 p(t)=c0+c1·t+c2·t²+c3·t³, t=q-x[i]:
#   c0=y[i], c1=m[i], c2=(3(y[i+1]-y[i])/dx-2m[i]-m[i+1])/dx, c3=((m[i]+m[i+1])/dx-2(y[i+1]-y[i])/dx²)/dx
ak_x, ak_y = [0.0, 1.0, 2.0, 3.0, 4.0], [0.0, 1.0, 0.0, 1.0, 0.0]
s = [(ak_y[i + 1] - ak_y[i]) / (ak_x[i + 1] - ak_x[i]) for i in range(4)]
nn = 5
m = []
for i in range(nn):
    sm2 = s[i - 2] if i >= 2 else 2 * s[0] - s[1]
    sm1 = s[i - 1] if i >= 1 else 2 * s[0] - s[1]
    sp0 = s[i] if i <= nn - 2 else 2 * s[nn - 2] - s[nn - 3]
    sp1 = s[i + 1] if i <= nn - 3 else 2 * s[nn - 2] - s[nn - 3]
    w1, w2 = abs(sp1 - sp0), abs(sm1 - sm2)
    m.append((w1 * sm1 + w2 * sp0) / (w1 + w2) if (w1 + w2) > 0 else (sm1 + sp0) / 2.0)
print("--- akima x={0,1,2,3,4} y={0,1,0,1,0}")
print(f"    s = {[repr(v) for v in s]}")
print(f"    m = {[repr(v) for v in m]}")
i = 2  # 区间 [2,3]，q=2.5 -> t=0.5
dx = ak_x[i + 1] - ak_x[i]
c0 = ak_y[i]
c1 = m[i]
c2 = (3.0 * (ak_y[i + 1] - ak_y[i]) / dx - 2.0 * m[i] - m[i + 1]) / dx
c3 = ((m[i] + m[i + 1]) / dx - 2.0 * (ak_y[i + 1] - ak_y[i]) / (dx * dx)) / dx
t = 0.5
ak_val = c0 + t * (c1 + t * (c2 + t * c3))
ak_der = c1 + t * (2.0 * c2 + 3.0 * t * c3)
p("akima q=2.5", ("p(2.5)", ak_val), ("p'(2.5)", ak_der),
  ("节点值 p(0)", ak_y[0]), ("节点值 p(2)", ak_y[2]))

# =============================================================================
# 8. 行列式/逆/特征值（2×2 闭式）
#    det [[a,b],[c,d]] = ad-bc;  inv = 1/det·[[d,-b],[-c,a]]
#    eig = (tr ± sqrt(tr²-4det))/2
# =============================================================================
print("=" * 70)
print("8. 矩阵黄金值 (2x2)")
print("=" * 70)
a, b, c, d = 4.0, 1.0, 2.0, 3.0  # [[4,1],[2,3]]
det = a * d - b * c
p("det/inverse [[4,1],[2,3]]",
  ("det", det),
  ("inv[0][0]", d / det), ("inv[0][1]", -b / det),
  ("inv[1][0]", -c / det), ("inv[1][1]", a / det))
tr = a + d
disc = math.sqrt(tr * tr - 4.0 * det)
l1 = (tr + disc) / 2.0
l2 = (tr - disc) / 2.0
p("eigval [[4,1],[2,3]]", ("λ1", l1), ("λ2", l2))
# 特征向量: λ1: (A-λ1 I)v=0 -> v=(1,1)/√2（归一化）; λ2: v=(1,-2)/√5
v1 = (1.0 / math.sqrt(2.0), 1.0 / math.sqrt(2.0))
v2 = (1.0 / math.sqrt(5.0), -2.0 / math.sqrt(5.0))
p("eigvec（单位化，顺序随 λ1/λ2）",
  ("v1_0", v1[0]), ("v1_1", v1[1]), ("v2_0", v2[0]), ("v2_1", v2[1]))
p("diag(2,3)", ("det", 6.0), ("eig", 2.0), ("eig", 3.0))
# 奇异阵 det [[1,2],[2,4]] = 0
p("det [[1,2],[2,4]]", ("det", 1.0 * 4.0 - 2.0 * 2.0))

# =============================================================================
# 9. 差分/峰点/过零/索引等杂项黄金值
# =============================================================================
print("=" * 70)
print("9. 杂项黄金值")
print("=" * 70)
delta16 = [SIN16[0]] + [SIN16[i] - SIN16[i - 1] for i in range(1, 16)]
pvec("delta(SIN16)", "delta", delta16)
pk = [0.0] * len(PK7)
for i in range(1, len(PK7) - 1):
    if PK7[i] > PK7[i - 1] and PK7[i] > PK7[i + 1]:
        pk[i] = PK7[i]
pvec("peaks(PK7)", "peaks", pk)
# 过零计数: (y[i-1]<0) != (y[i]<0) 记一次（0 归非负侧）
zc_sine = sum(1 for i in range(1, 16) if (SIN16[i - 1] < 0) != (SIN16[i] < 0))
zc_s = sum(1 for i in range(1, 3) if ([-1.0, 2.0, -3.0][i - 1] < 0) != ([-1.0, 2.0, -3.0][i] < 0))
p("zerocrossings", ("SIN16（首末同侧, 只在 π 处 0->负 记 1 次）", float(zc_sine)),
  ("{-1,2,-3}", float(zc_s)))
p("indexof", ("indexofmax(pi数字)=首9在idx5", 5.0), ("indexofmin(pi数字)=首1在idx1", 1.0),
  ("indexofmax(PK7)=3在idx5", 5.0), ("indexofmin(PK7)=0在idx0", 0.0))
# intercepts y={-1,2,-3} x={0,1,2}: 段间线性求交
x01 = 0.0 + (0.0 - (-1.0)) * (1.0 - 0.0) / (2.0 - (-1.0))   # 1/3
x12 = 1.0 + (0.0 - 2.0) * (2.0 - 1.0) / (-3.0 - 2.0)        # 1.4
p("intercepts {-1,2,-3}@{0,1,2}", ("x*", x01), ("x*", x12))
# intersect: a={-1,2,-3} vs b=常数3（同 x 网格）: d=a-3={-4,-1,-6} 无交点;
# 实测用 a={1,2,3} vs b=常数 2: d={-1,0,1} 交点 x=1
p("intersect {1,2,3} vs 常数2", ("x*", 1.0))
# expfit y=2·e^{0.3k}: 返回精确输入值
ef = [2.0 * math.exp(0.3 * k) for k in range(4)]
pvec("expfit 理想数据 y=2e^{0.3k}", "expfit", ef)
# rms(delta(pi数字))：实现/文档约定 out[0]=0, out[i]=y[i]-y[i-1]
d16 = [0.0] + [D16[i] - D16[i - 1] for i in range(1, 16)]
p("delta 约定 out[0]=0", ("mean(delta(pi数字16))", sum(d16) / 16.0),
  ("rms(delta(pi数字16))", math.sqrt(sum(v * v for v in d16) / 16.0)))
p("mean(cat(y,y)) y={1,2,3}", ("mean", 2.0), ("sum", 12.0))
# logint: log10 域线性插值
lg_x, lg_y = [1.0, 10.0, 100.0], [0.0, 1.0, 2.0]
q = 10.0 ** 0.5
lv = lg_y[0] + (lg_y[1] - lg_y[0]) * (math.log10(q) - 0.0) / 1.0
p("logint(√10)", ("y", lv))

# =============================================================================
# 10. 本轮新增函数（官方 Templex htm 语义）独立黄金值
#    cdf/invcdf: statistics.NormalDist（与 C++ erf/牛顿法完全独立）
# =============================================================================
print("=" * 70)
print("10. cdf/invcdf（标准正态）黄金值")
print("=" * 70)
ND = statistics.NormalDist()
p("标准正态",
  ("cdf(0)", ND.cdf(0.0)),
  ("cdf(1.96)", ND.cdf(1.96)),
  ("cdf(-1.5)", ND.cdf(-1.5)),
  ("cdf(2.3)", ND.cdf(2.3)),
  ("invcdf(0.5)", ND.inv_cdf(0.5)),
  ("invcdf(0.975)", ND.inv_cdf(0.975)),
  ("invcdf(0.025)", ND.inv_cdf(0.025)),
  ("roundtrip invcdf(cdf(2.3))", ND.inv_cdf(ND.cdf(2.3))))

# -----------------------------------------------------------------------------
# pdf/bins（手算分箱）：pi数字16点 lo=1 hi=9 nb=4 step=2
#   idx = int((v-lo)/range*nb)，hi 落入末箱（clamp）
# -----------------------------------------------------------------------------
print("--- pdf/bins 手算分箱")
lo, hi, nb = 1.0, 9.0, 4
cnt = [0] * nb
for v in D16:
    idx = min(nb - 1, int((v - lo) / (hi - lo) * nb))
    cnt[idx] += 1
print(f"    pdf(pi16, 4)  = {cnt}")
print(f"    bins(pi16, 4) = {[lo + (k + 0.5) * (hi - lo) / nb for k in range(nb)]}")
c4y = [-1.0, 2.0, -3.0]
lo4, hi4, nb4 = -3.0, 2.0, 5
cnt4 = [0] * nb4
for v in c4y:
    cnt4[min(nb4 - 1, int((v - lo4) / (hi4 - lo4) * nb4))] += 1
print(f"    pdf({{−1,2,−3}}, 5) = {cnt4}")
print(f"    bins({{−1,2,−3}}, 5) = {[lo4 + (k + 0.5) * (hi4 - lo4) / nb4 for k in range(nb4)]}")

# -----------------------------------------------------------------------------
# suppress（官方示例）：{1,1,1E6,2,2} 阈值 0.9 → 夹角余弦>阈值取两邻点均值
# -----------------------------------------------------------------------------
sx, sy = [0.0, 1.0, 2.0, 3.0, 4.0], [1.0, 1.0, 1.0e6, 2.0, 2.0]
sup = list(sy)
for i in range(1, 4):
    ax, ay = sx[i - 1] - sx[i], sy[i - 1] - sy[i]
    bx, by = sx[i + 1] - sx[i], sy[i + 1] - sy[i]
    cosang = (ax * bx + ay * by) / (math.hypot(ax, ay) * math.hypot(bx, by))
    print(f"    suppress 点{i}: cos={repr(cosang)} 阈值0.9 -> {'替换' if cosang > 0.9 else '保留'}")
    if cosang > 0.9:
        sup[i] = (sy[i - 1] + sy[i + 1]) / 2.0
print(f"    suppress 结果 = {sup}  （官方: {1, 1, 1.5, 2, 2}）")

# -----------------------------------------------------------------------------
# mstep 三种插值（s=x 归一化进度; y=y0+(y1-y0)f(s)）：
#   key1 STEP   f=3s²-2s³;  key2 STEP5 f=6s⁵-15s⁴+10s³;  key3 HAVSIN f=sin²(πs/2)
# -----------------------------------------------------------------------------
print("--- mstep 手算（步进 0->4 跨 x 0..2）")
for key, name, f in [(1, "STEP", lambda s: s * s * (3 - 2 * s)),
                     (2, "STEP5", lambda s: s ** 3 * (10 + s * (-15 + 6 * s))),
                     (3, "HAVSIN", lambda s: math.sin(math.pi * s / 2) ** 2)]:
    vals = [4 * f(s) for s in (0.25, 0.5, 0.75)]
    print(f"    key={key} {name}: f(0.25)={repr(f(0.25))} -> y(0.5)={repr(vals[0])}"
          f", y(1)={repr(vals[1])}, y(1.5)={repr(vals[2])}")

# -----------------------------------------------------------------------------
# frf 族：input==output → H≡1（复数除法逐 bin 精确）；长度=≥N 最小 2 的幂
# -----------------------------------------------------------------------------
print("--- frf: frfmag(input==output) = 全 1（解析），长度: N=5 -> 8, N=16 -> 16")

# -----------------------------------------------------------------------------
# blockfft（8 点块平均，O(n²) DFT，未归一化双边谱）：pi数字16点 bs=8
# -----------------------------------------------------------------------------
def dft_raw(x):
    N = len(x)
    return [sum(x[t] * cmath.exp(-2j * math.pi * k * t / N) for t in range(N))
            for k in range(N)]

def block_avg(vec, bs, ov):
    step = bs - ov
    starts = [s for s in range(0, len(vec) - bs + 1, step)]
    acc = [0j] * bs
    for s in starts:
        F = dft_raw(vec[s:s + bs])
        for k in range(bs):
            acc[k] += F[k]
    n = len(starts)
    return [v / n for v in acc], n

print("--- blockfft 黄金值 (pi数字16点)")
for bs, ov in [(8, 0), (8, 4)]:
    avg, nblk = block_avg(D16, bs, ov)
    tag = f"bs={bs} ov={ov} ({nblk}块)"
    pvec(f"blockfftmag(pi16, {bs}, {ov})", f"mag_{bs}_{ov}", [abs(v) for v in avg])
    pvec(f"blockfftreal(pi16, {bs}, {ov})", f"re_{bs}_{ov}", [v.real for v in avg])
    pvec(f"blockfftimag(pi16, {bs}, {ov})", f"im_{bs}_{ov}", [v.imag for v in avg])
    pvec(f"blockfftphase(pi16, {bs}, {ov})", f"ph_{bs}_{ov}",
         [math.atan2(v.imag, v.real) for v in avg])
print("    手算: blockfftmag(常数2×7点, 4, 0) = FFT{2,2,2,2} = {8,0,0,0}（1 块）")

# -----------------------------------------------------------------------------
# psd5（官方算例复算）：256 点 fs=512；块 128 重叠 64；周期 Hann（分母 n）；
# 逐块去均值 + 幅值补偿(除 mean(w))；PSD=|X|²/(2N²)；块平均后除 (1+overlap/block)
# 官方 htm：PSD(16)=2.0833 PSD(20)=8.3333 PSD(24)=2.0833 PSD(44)=1.3333
#           PSD(48)=5.3333 PSD(52)=1.3333（分辨率 4Hz）
# -----------------------------------------------------------------------------
print("--- psd5 官方算例独立复算")
fs = 512.0
t256 = [k / fs for k in range(256)]
sig = [6.0 + 10.0 * math.cos(2 * math.pi * 20 * t + math.pi / 6)
       + 8.0 * math.cos(2 * math.pi * 48 * t + math.pi / 3) for t in t256]
bs5, ov5 = 128, 64
step5 = bs5 - ov5
acc5 = [0.0] * bs5
nblk5 = 0
for s in range(0, len(sig) - bs5 + 1, step5):
    blk = sig[s:s + bs5]
    mean = sum(blk) / bs5
    w5 = [0.5 * (1 - math.cos(2 * math.pi * i / bs5)) for i in range(bs5)]
    meanw = sum(w5) / bs5
    X = dft_raw([(blk[i] - mean) * w5[i] / meanw for i in range(bs5)])
    for k in range(bs5):
        acc5[k] += (X[k].real ** 2 + X[k].imag ** 2) / (2.0 * bs5 * bs5)
    nblk5 += 1
psd5 = [v / (nblk5 * (1.0 + ov5 / bs5)) for v in acc5]
print(f"    (块数={nblk5}, olNorm={1.0 + ov5 / bs5})")
pvec("psd5 官方算例 128 bin", "psd5", psd5)
print(f"    检查: PSD[4]={repr(psd5[4])} (期望 25/12={25 / 12})")
print(f"    检查: PSD[5]={repr(psd5[5])} (期望 25/3={25 / 3})")
print(f"    检查: PSD[12]={repr(psd5[12])} (期望 16/3={16 / 3})")
sig_bins = {4, 5, 6, 11, 12, 13, 115, 116, 117, 122, 123, 124}  # 含双边镜像
mx = max(abs(psd5[k]) for k in range(128) if k not in sig_bins)
print(f"    其余 bin（{128 - len(sig_bins)} 个）最大值 = {mx}")

# -----------------------------------------------------------------------------
# asdcal（10@20Hz 块 128，周期 Hann 未幅值补偿）：amp=2|X|/N（edge 不加倍）
#   中心 bin 幅值 = A·mean(w) = A/2；侧 bin = A/4；矩形窗中心 bin = A
# -----------------------------------------------------------------------------
print("--- asdcal 独立复算 (10·cos(2π·20t), t=k/512, 128 点 1 块)")
t128 = [k / fs for k in range(128)]
a128 = [10.0 * math.cos(2 * math.pi * 20 * t) for t in t128]
Xa = dft_raw([a128[i] * 0.5 * (1 - math.cos(2 * math.pi * i / 128)) for i in range(128)])
ampH = [(1.0 if (k == 0 or k == 64) else 2.0) * abs(Xa[k]) / 128.0 for k in range(128)]
Xr = dft_raw(a128)
ampR = [(1.0 if (k == 0 or k == 64) else 2.0) * abs(Xr[k]) / 128.0 for k in range(128)]
print(f"    Hann: amp[4]={repr(ampH[4])} amp[5]={repr(ampH[5])} amp[6]={repr(ampH[6])}"
      f" amp[122..124]={repr(ampH[122])},{repr(ampH[123])},{repr(ampH[124])}"
      f" 其余max={max(abs(v) for k, v in enumerate(ampH) if k not in (4, 5, 6, 122, 123, 124))}")
print(f"    Rect: amp[5]={repr(ampR[5])} amp[123]={repr(ampR[123])}"
      f" 其余max={max(abs(v) for k, v in enumerate(ampR) if k not in (5, 123))}")
print(f"    type1: amp[5]/√2 = {repr(ampH[5] / math.sqrt(2.0))}")
print(f"    type3(PSD): amp[5]²/2/fs = {repr(ampH[5] ** 2 / 2.0 / fs)}")

# -----------------------------------------------------------------------------
# batch（FFT 理想滤波）：16 点 dt=0.5（fs=2, Nyq=1）；0.25Hz 整周期正弦
#   带通 [0.1,0.4] → 砖墙直通（=原信号）；高通 low=0.5 → 全滤除
# -----------------------------------------------------------------------------
print("--- batch 独立复算")
xb = [0.5 * k for k in range(16)]
yb = [math.cos(2 * math.pi * 0.25 * t) for t in xb]
Xb = dft_raw(yb)
def batch_model(y, low, high):
    X = dft_raw(y)
    n = len(y)
    dt = 0.5
    for k in range(n):
        f = min(k, n - k) / n / dt
        if high == 0.0:
            keep = f >= low - 1e-12
        elif low == 0.0:
            keep = f <= high + 1e-12
        elif high > low:
            keep = low - 1e-12 <= f <= high + 1e-12
        else:
            keep = not (high - 1e-12 <= f <= low + 1e-12)
        if not keep:
            X[k] = 0j
    return [v.real for v in
            [sum(X[k] * cmath.exp(2j * math.pi * k * t / n) / n for k in range(n))
             for t in range(n)]]
bp = batch_model(yb, 0.1, 0.4)
hp = batch_model(yb, 0.5, 0.0)
print(f"    带通[0.1,0.4] 与输入最大偏差 = {max(abs(a - b) for a, b in zip(bp, yb))}")
print(f"    高通[0.5,0] 输出最大绝对值 = {max(abs(v) for v in hp)}")
# batchpolyfit：注意——有限窗上 y=cos+t 的一次 LS 拟合趋势 ≠ 真实趋势 t
# （Σx·cos = −4 ≠ 0，cos 与 x 相关），实现按"LS 扣趋势+带通+回加"独立复算：
# 法方程（double）[[16,60],[60,310]]·[c0,c1]=[Σy,Σxy]
ybt = [math.cos(2 * math.pi * 0.25 * t) + t for t in xb]
bpy_n = 16
bpy_ata = [[sum(xb[i] ** (r + c) for i in range(bpy_n)) for c in range(2)]
           for r in range(2)]
bpy_aty = [sum((xb[i] ** r) * ybt[i] for i in range(bpy_n)) for r in range(2)]
bM = [row[:] + [bpy_aty[i]] for i, row in enumerate(bpy_ata)]
if abs(bM[0][0]) < abs(bM[1][0]):
    bM[0], bM[1] = bM[1], bM[0]
bf = bM[1][0] / bM[0][0]
bM[1] = [bM[1][j] - bf * bM[0][j] for j in range(3)]
bc1 = bM[1][2] / bM[1][1]
bc0 = (bM[0][2] - bM[0][1] * bc1) / bM[0][0]
bptrend = [bc0 + bc1 * x for x in xb]
bpfout = [bptrend[i] + v for i, v in enumerate(
    batch_model([ybt[i] - bptrend[i] for i in range(bpy_n)], 0.1, 0.4))]
print("--- batchpolyfit 独立复算（LS 趋势非精确直线！）")
print(f"    coef = [{repr(bc0)!r}, {repr(bc1)!r}]")
pvec("batchpolyfit(x, y, 0.1, 0.4, 1) 期望输出", "bpfout", bpfout)
print(f"    与输入最大偏差 = {max(abs(a - b) for a, b in zip(bpfout, ybt))}（非缺陷）")

# -----------------------------------------------------------------------------
# irfilter（官方式手算）：y[k]=Σb[i]x[k-i]−Σa[i]y[k-i-1]（a0=1 省略）
# -----------------------------------------------------------------------------
x3 = [1.0, 2.0, 3.0]
def ir_model(x, b, a):
    out = [0.0] * len(x)
    for k in range(len(x)):
        acc = sum(b[i] * x[k - i] for i in range(len(b)) if k - i >= 0)
        acc -= sum(a[i] * out[k - i - 1] for i in range(len(a)) if k - i - 1 >= 0)
        out[k] = acc
    return out
print("--- irfilter 手算 (x={1,2,3})")
print(f"    FIR {{0.5,0.5}}      = {ir_model(x3, [0.5, 0.5], [])}")
print(f"    FIR {{1}} IIR {{1}}   = {ir_model(x3, [1], [1])}")
print(f"    FIR {{1}} IIR {{1,0.5}} = {ir_model(x3, [1], [1, 0.5])}")

# -----------------------------------------------------------------------------
# saefilter（SAE 810813 双线性二阶 Butterworth 零相位双向）：
#   fL=2.5·class, wn=2πfL, K=2/dt, B=√2wn, C=wn²
#   d0=1/(K²+BK+C), d1=(-2K²+2C)d0, d2=(K²-BK+C)d0, b=C·d0·{1,2,1}
#   常数输入 → DC 增益 1（双向后中段精确，端部瞬态）
# -----------------------------------------------------------------------------
def sae_model(x, y, cfc):
    dt = (x[-1] - x[0]) / (len(x) - 1)
    fsv = 1.0 / dt
    if fsv < 3.2 * cfc:
        return list(y)
    wn = 2 * math.pi * 2.5 * cfc
    K, B, C = 2.0 / dt, math.sqrt(2.0) * wn, wn * wn
    d0 = 1.0 / (K * K + B * K + C)
    d1, d2 = (-2 * K * K + 2 * C) * d0, (K * K - B * K + C) * d0
    b0, b1, b2 = C * d0, 2 * C * d0, C * d0
    def biq(v):
        o = [0.0] * len(v)
        for k in range(len(v)):
            s = b0 * v[k]
            if k >= 1:
                s += b1 * v[k - 1] - d1 * o[k - 1]
            if k >= 2:
                s += b2 * v[k - 2] - d2 * o[k - 2]
            o[k] = s
        return o
    f = biq(y)[::-1]
    r = biq(f)[::-1]
    return r
xs128 = [k / fs for k in range(128)]
const5 = sae_model(xs128, [5.0] * 128, 60)
devs = [abs(v - 5.0) for v in const5]
print("--- saefilter 常数5（class 60, fs=512）独立复算")
print(f"    全体最大偏差 = {max(devs)}")
print(f"    中段[8..119] 最大偏差 = {max(devs[8:120])}")
print(f"    out[0..7] = {const5[:8]}")
print(f"    out[120..127] = {const5[120:]}")

# -----------------------------------------------------------------------------
# nr / getval2 / iffunc / array（官方示例）
# -----------------------------------------------------------------------------
print("--- 聚合/数组官方示例")
print("    nr({0,1,2},{1,2,3},2.5) = 1.5（线性段精确）；preload=2 节点命中 x=1")
print("    getval2({1,2,3,4,5},{4,5,6,7,8},2) = 5（官方）；首实例 {1,2,3,2}/{4,5,6,7} value=2 -> 5")
print("    iffunc(1,2,3)=2；iffunc(0,2,3)=3")
print("    array(3)={0,0,0}；array(2,3)=6 个 0")

print("\nDONE")
