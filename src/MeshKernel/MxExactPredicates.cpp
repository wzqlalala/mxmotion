#include "MeshKernel/MxExactPredicates.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

// 基于 J.R. Shewchuk 1996 公有领域论文《Adaptive Precision Floating-Point Arithmetic and Fast Robust Geometric Predicates》
// 使用 Dekker / Knuth 无误差变换实现自适应浮点快速滤波 + 精确展开回退，彻底消除外部 GPL/AGPL 动态库依赖。
namespace MxMesh
{
    namespace
    {
        // Knuth Two-Sum: x = a + b (丸入值), y = 精确舍入误差 (a + b == x + y)
        inline void twoSum(double a, double b, double& x, double& y) noexcept
        {
            x = a + b;
            const volatile double bvirt = x - a;
            const double avirt = x - bvirt;
            const double bround = b - bvirt;
            const double around = a - avirt;
            y = around + bround;
        }

        inline void twoDiff(double a, double b, double& x, double& y) noexcept
        {
            x = a - b;
            const volatile double bvirt = a - x;
            const double avirt = x + bvirt;
            const double bround = bvirt - b;
            const double around = a - avirt;
            y = around + bround;
        }

        // Veltkamp Splitting + Dekker Two-Product (支持无硬件 FMA 与有 FMA 的所有 CPU 架构，防止编译器结合律合并)
        inline void splitDouble(double a, double splitter, double& ahi, double& alo) noexcept
        {
            const volatile double c = splitter * a;
            const volatile double abig = c - a;
            ahi = c - abig;
            alo = a - ahi;
        }

        inline void twoProduct(double a, double b, double splitter, double& x, double& y) noexcept
        {
            x = a * b;
            double ahi = 0.0, alo = 0.0, bhi = 0.0, blo = 0.0;
            splitDouble(a, splitter, ahi, alo);
            splitDouble(b, splitter, bhi, blo);
            const double err1 = x - (ahi * bhi);
            const double err2 = err1 - (alo * bhi);
            const double err3 = err2 - (ahi * blo);
            y = (alo * blo) - err3;
        }

        // 零消除精确展开求和: h = e + f (按绝对值非递减排列的无重叠浮点展开)
        std::vector<double> expansionSumZeroElim(const std::vector<double>& e, const std::vector<double>& f)
        {
            if (e.empty()) return f;
            if (f.empty()) return e;

            std::vector<double> h;
            h.reserve(e.size() + f.size());

            std::size_t ei = 0, fi = 0;
            double Q = 0.0;
            if (std::abs(f[0]) > std::abs(e[0]))
                Q = e[ei++];
            else
                Q = f[fi++];

            double hh = 0.0;
            if (ei < e.size() && fi < f.size())
            {
                double enow = e[ei];
                double fnow = f[fi];
                if (std::abs(fnow) > std::abs(enow))
                {
                    twoSum(Q, enow, Q, hh);
                    ++ei;
                }
                else
                {
                    twoSum(Q, fnow, Q, hh);
                    ++fi;
                }
                if (hh != 0.0)
                    h.push_back(hh);

                while (ei < e.size() && fi < f.size())
                {
                    enow = e[ei];
                    fnow = f[fi];
                    if (std::abs(fnow) > std::abs(enow))
                    {
                        twoSum(Q, enow, Q, hh);
                        ++ei;
                    }
                    else
                    {
                        twoSum(Q, fnow, Q, hh);
                        ++fi;
                    }
                    if (hh != 0.0)
                        h.push_back(hh);
                }
            }

            while (ei < e.size())
            {
                twoSum(Q, e[ei++], Q, hh);
                if (hh != 0.0)
                    h.push_back(hh);
            }
            while (fi < f.size())
            {
                twoSum(Q, f[fi++], Q, hh);
                if (hh != 0.0)
                    h.push_back(hh);
            }
            if (Q != 0.0 || h.empty())
                h.push_back(Q);
            return h;
        }

        // 标量与精确展开无误差乘积: h = e * b
        std::vector<double> scaleExpansionZeroElim(const std::vector<double>& e, double b, double splitter)
        {
            if (e.empty() || b == 0.0)
                return {0.0};

            std::vector<double> h;
            h.reserve(e.size() * 2);

            double Q = 0.0, hh = 0.0;
            twoProduct(e[0], b, splitter, Q, hh);
            if (hh != 0.0)
                h.push_back(hh);

            for (std::size_t i = 1; i < e.size(); ++i)
            {
                double Ti = 0.0, ti = 0.0;
                twoProduct(e[i], b, splitter, Ti, ti);
                double sum1 = 0.0;
                twoSum(Q, ti, sum1, hh);
                if (hh != 0.0)
                    h.push_back(hh);
                twoSum(Ti, sum1, Q, hh);
                if (hh != 0.0)
                    h.push_back(hh);
            }
            if (Q != 0.0 || h.empty())
                h.push_back(Q);
            return h;
        }

        std::vector<double> negateExpansion(std::vector<double> e)
        {
            for (double& v : e)
                v = -v;
            return e;
        }

        std::vector<double> exactDiff(double a, double b)
        {
            double x = 0.0, y = 0.0;
            twoDiff(a, b, x, y);
            if (y != 0.0)
                return {y, x};
            return {x};
        }

        std::vector<double> mulExpansion(const std::vector<double>& a,
                                         const std::vector<double>& b,
                                         double splitter)
        {
            std::vector<double> acc{0.0};
            for (double bv : b)
            {
                if (bv != 0.0)
                    acc = expansionSumZeroElim(acc, scaleExpansionZeroElim(a, bv, splitter));
            }
            return acc;
        }

        // 展开最高有效项给出精确符号，总和给出精确浮点近似值
        double estimateExpansion(const std::vector<double>& e) noexcept
        {
            if (e.empty())
                return 0.0;
            double q = e[0];
            for (std::size_t i = 1; i < e.size(); ++i)
                q += e[i];
            // 若尾项被大数淹没但精确展开非零，则最高有效位 e.back() 的符号即为严格精确符号
            if (q == 0.0 && e.back() != 0.0)
                return e.back();
            return q;
        }

        std::vector<double> det2x2Exact(const std::vector<double>& a00,
                                        const std::vector<double>& a01,
                                        const std::vector<double>& a10,
                                        const std::vector<double>& a11,
                                        double splitter)
        {
            const auto p1 = mulExpansion(a00, a11, splitter);
            const auto p2 = negateExpansion(mulExpansion(a01, a10, splitter));
            return expansionSumZeroElim(p1, p2);
        }

        std::vector<double> det3x3Exact(const std::array<std::array<std::vector<double>, 3>, 3>& m,
                                        double splitter)
        {
            const auto m0 = det2x2Exact(m[1][1], m[1][2], m[2][1], m[2][2], splitter);
            const auto m1 = det2x2Exact(m[1][0], m[1][2], m[2][0], m[2][2], splitter);
            const auto m2 = det2x2Exact(m[1][0], m[1][1], m[2][0], m[2][1], splitter);

            auto term0 = mulExpansion(m[0][0], m0, splitter);
            auto term1 = negateExpansion(mulExpansion(m[0][1], m1, splitter));
            auto term2 = mulExpansion(m[0][2], m2, splitter);
            return expansionSumZeroElim(expansionSumZeroElim(term0, term1), term2);
        }
    } // namespace

    void ExactPredicates::exactinit(int /*verbose*/, double /*maxx*/, double /*maxy*/, double /*maxz*/) noexcept
    {
        // 动态探测 IEEE-754 双精度机器精度与 Veltkamp 分裂常数
        volatile double half = 0.5;
        volatile double eps = 1.0;
        volatile double split = 1.0;
        volatile double check = 1.0;
        bool everyOther = true;
        do
        {
            const double lastcheck = check;
            eps *= half;
            if (everyOther)
                split *= 2.0;
            everyOther = !everyOther;
            check = 1.0 + eps;
            if (check == 1.0 || check == lastcheck)
                break;
        } while (true);
        split += 1.0;

        m_epsilon        = eps;
        m_splitter       = split;
        m_resulterrbound = (3.0 + 8.0 * eps) * eps;
        m_ccwerrboundA   = (3.0 + 16.0 * eps) * eps;
        m_o3derrboundA   = (7.0 + 56.0 * eps) * eps;
        m_iccerrboundA   = (10.0 + 96.0 * eps) * eps;
        m_isperrboundA   = (16.0 + 224.0 * eps) * eps;
    }

    double ExactPredicates::orient2d(const double* pa, const double* pb, const double* pc) const noexcept
    {
        const double detleft  = (pa[0] - pc[0]) * (pb[1] - pc[1]);
        const double detright = (pa[1] - pc[1]) * (pb[0] - pc[0]);
        const double det      = detleft - detright;

        double detsum = 0.0;
        if (detleft > 0.0)
        {
            if (detright <= 0.0) return det;
            detsum = detleft + detright;
        }
        else if (detleft < 0.0)
        {
            if (detright >= 0.0) return det;
            detsum = -detleft - detright;
        }
        else
        {
            return det;
        }

        const double errbound = m_ccwerrboundA * detsum;
        if (det >= errbound || -det >= errbound)
            return det;

        const auto acx = exactDiff(pa[0], pc[0]);
        const auto acy = exactDiff(pa[1], pc[1]);
        const auto bcx = exactDiff(pb[0], pc[0]);
        const auto bcy = exactDiff(pb[1], pc[1]);
        return estimateExpansion(det2x2Exact(acx, acy, bcx, bcy, m_splitter));
    }

    double ExactPredicates::orient3d(const double* pa,
                                     const double* pb,
                                     const double* pc,
                                     const double* pd) const noexcept
    {
        const double adx = pa[0] - pd[0];
        const double bdx = pb[0] - pd[0];
        const double cdx = pc[0] - pd[0];
        const double ady = pa[1] - pd[1];
        const double bdy = pb[1] - pd[1];
        const double cdy = pc[1] - pd[1];
        const double adz = pa[2] - pd[2];
        const double bdz = pb[2] - pd[2];
        const double cdz = pc[2] - pd[2];

        const double bdxcdy = bdx * cdy;
        const double cdxbdy = cdx * bdy;
        const double cdxady = cdx * ady;
        const double adxcdy = adx * cdy;
        const double adxbdy = adx * bdy;
        const double bdxady = bdx * ady;

        const double det = adz * (bdxcdy - cdxbdy)
                         + bdz * (cdxady - adxcdy)
                         + cdz * (adxbdy - bdxady);

        const double permanent = (std::abs(bdxcdy) + std::abs(cdxbdy)) * std::abs(adz)
                               + (std::abs(cdxady) + std::abs(adxcdy)) * std::abs(bdz)
                               + (std::abs(adxbdy) + std::abs(bdxady)) * std::abs(cdz);
        const double errbound = m_o3derrboundA * permanent;
        if ((det > errbound || -det > errbound) && std::isfinite(det))
            return det;

        std::array<std::array<std::vector<double>, 3>, 3> m{{
            {{exactDiff(pa[0], pd[0]), exactDiff(pa[1], pd[1]), exactDiff(pa[2], pd[2])}},
            {{exactDiff(pb[0], pd[0]), exactDiff(pb[1], pd[1]), exactDiff(pb[2], pd[2])}},
            {{exactDiff(pc[0], pd[0]), exactDiff(pc[1], pd[1]), exactDiff(pc[2], pd[2])}}
        }};
        return estimateExpansion(det3x3Exact(m, m_splitter));
    }

    double ExactPredicates::incircle(const double* pa,
                                     const double* pb,
                                     const double* pc,
                                     const double* pd) const noexcept
    {
        const double adx = pa[0] - pd[0];
        const double bdx = pb[0] - pd[0];
        const double cdx = pc[0] - pd[0];
        const double ady = pa[1] - pd[1];
        const double bdy = pb[1] - pd[1];
        const double cdy = pc[1] - pd[1];

        const double bdxcdy = bdx * cdy;
        const double cdxbdy = cdx * bdy;
        const double alift  = adx * adx + ady * ady;

        const double cdxady = cdx * ady;
        const double adxcdy = adx * cdy;
        const double blift  = bdx * bdx + bdy * bdy;

        const double adxbdy = adx * bdy;
        const double bdxady = bdx * ady;
        const double clift  = cdx * cdx + cdy * cdy;

        const double det = alift * (bdxcdy - cdxbdy)
                         + blift * (cdxady - adxcdy)
                         + clift * (adxbdy - bdxady);

        const double permanent = (std::abs(bdxcdy) + std::abs(cdxbdy)) * alift
                               + (std::abs(cdxady) + std::abs(adxcdy)) * blift
                               + (std::abs(adxbdy) + std::abs(bdxady)) * clift;
        const double errbound = m_iccerrboundA * permanent;
        if ((det > errbound || -det > errbound) && std::isfinite(det))
            return det;

        const auto eax = exactDiff(pa[0], pd[0]);
        const auto eay = exactDiff(pa[1], pd[1]);
        const auto ebx = exactDiff(pb[0], pd[0]);
        const auto eby = exactDiff(pb[1], pd[1]);
        const auto ecx = exactDiff(pc[0], pd[0]);
        const auto ecy = exactDiff(pc[1], pd[1]);

        const auto ea2 = expansionSumZeroElim(mulExpansion(eax, eax, m_splitter), mulExpansion(eay, eay, m_splitter));
        const auto eb2 = expansionSumZeroElim(mulExpansion(ebx, ebx, m_splitter), mulExpansion(eby, eby, m_splitter));
        const auto ec2 = expansionSumZeroElim(mulExpansion(ecx, ecx, m_splitter), mulExpansion(ecy, ecy, m_splitter));

        std::array<std::array<std::vector<double>, 3>, 3> m{{
            {{eax, eay, ea2}},
            {{ebx, eby, eb2}},
            {{ecx, ecy, ec2}}
        }};
        return estimateExpansion(det3x3Exact(m, m_splitter));
    }

    double ExactPredicates::insphere(const double* pa,
                                     const double* pb,
                                     const double* pc,
                                     const double* pd,
                                     const double* pe) const noexcept
    {
        const double aex = pa[0] - pe[0];
        const double bex = pb[0] - pe[0];
        const double cex = pc[0] - pe[0];
        const double dex = pd[0] - pe[0];
        const double aey = pa[1] - pe[1];
        const double bey = pb[1] - pe[1];
        const double cey = pc[1] - pe[1];
        const double dey = pd[1] - pe[1];
        const double aez = pa[2] - pe[2];
        const double bez = pb[2] - pe[2];
        const double cez = pc[2] - pe[2];
        const double dez = pd[2] - pe[2];

        const double ab = aex * bey - bex * aey;
        const double bc = bex * cey - cex * bey;
        const double cd = cex * dey - dex * cey;
        const double da = dex * aey - aex * dey;
        const double ac = aex * cey - cex * aey;
        const double bd = bex * dey - dex * bey;

        const double abc = aez * bc - bez * ac + cez * ab;
        const double bcd = bez * cd - cez * bd + dez * bc;
        const double cda = cez * da + dez * ac + aez * cd;
        const double dab = dez * ab + aez * bd + bez * da;

        const double alift = aex * aex + aey * aey + aez * aez;
        const double blift = bex * bex + bey * bey + bez * bez;
        const double clift = cex * cex + cey * cey + cez * cez;
        const double dlift = dex * dex + dey * dey + dez * dez;

        const double det = (dlift * abc - clift * dab) + (blift * cda - alift * bcd);

        const double aezplus = std::abs(aez);
        const double bezplus = std::abs(bez);
        const double cezplus = std::abs(cez);
        const double dezplus = std::abs(dez);
        const double aexbeyplus = std::abs(aex * bey) + std::abs(bex * aey);
        const double bexceyplus = std::abs(bex * cey) + std::abs(cex * bey);
        const double cexdeyplus = std::abs(cex * dey) + std::abs(dex * cey);
        const double dexaeyplus = std::abs(dex * aey) + std::abs(aex * dey);
        const double aexceyplus = std::abs(aex * cey) + std::abs(cex * aey);
        const double bexdeyplus = std::abs(bex * dey) + std::abs(dex * bey);

        const double permanent =
            ((cexdeyplus * bezplus + bexdeyplus * cezplus + bexceyplus * dezplus) * alift
           + (dexaeyplus * cezplus + aexceyplus * dezplus + cexdeyplus * aezplus) * blift)
          + ((aexbeyplus * dezplus + bexdeyplus * aezplus + dexaeyplus * bezplus) * clift
           + (bexceyplus * aezplus + aexceyplus * bezplus + aexbeyplus * cezplus) * dlift);

        const double errbound = m_isperrboundA * permanent;
        if ((det > errbound || -det > errbound) && std::isfinite(det))
            return det;

        // 精确 4x4 Laplace 展开回退
        std::array<std::array<std::vector<double>, 4>, 4> rows;
        const double* pts[4] = {pa, pb, pc, pd};
        for (int r = 0; r < 4; ++r)
        {
            rows[r][0] = exactDiff(pts[r][0], pe[0]);
            rows[r][1] = exactDiff(pts[r][1], pe[1]);
            rows[r][2] = exactDiff(pts[r][2], pe[2]);
            const auto x2 = mulExpansion(rows[r][0], rows[r][0], m_splitter);
            const auto y2 = mulExpansion(rows[r][1], rows[r][1], m_splitter);
            const auto z2 = mulExpansion(rows[r][2], rows[r][2], m_splitter);
            rows[r][3] = expansionSumZeroElim(expansionSumZeroElim(x2, y2), z2);
        }

        std::vector<double> total{0.0};
        for (int col = 0; col < 4; ++col)
        {
            std::array<std::array<std::vector<double>, 3>, 3> sub;
            for (int r = 1; r < 4; ++r)
            {
                int sc = 0;
                for (int c = 0; c < 4; ++c)
                {
                    if (c == col) continue;
                    sub[r - 1][sc++] = rows[r][c];
                }
            }
            auto cofactor = mulExpansion(rows[0][col], det3x3Exact(sub, m_splitter), m_splitter);
            if ((col % 2) == 1)
                cofactor = negateExpansion(std::move(cofactor));
            total = expansionSumZeroElim(total, cofactor);
        }
        return estimateExpansion(total);
    }
} // namespace MxMesh
