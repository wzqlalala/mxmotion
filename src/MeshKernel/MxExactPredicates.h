#pragma once

namespace MxMesh
{
    // 基于 J.R. Shewchuk (1996, Public Domain) IEEE-754 无误差浮点变换与自适应展开算术的精确几何谓词实现
    // 零外部闭源/GPL/AGPL 库依赖，跨平台支持 Windows 与国产 Linux (x86_64 / ARM64 / LoongArch64 / SW64)
    class ExactPredicates
    {
    public:
        ExactPredicates() noexcept { exactinit(); }

        void exactinit(int verbose = 0,
                       double maxx = 1.0,
                       double maxy = 1.0,
                       double maxz = 1.0) noexcept;

        double orient2d(const double* pa, const double* pb, const double* pc) const noexcept;
        double orient3d(const double* pa, const double* pb, const double* pc, const double* pd) const noexcept;
        double incircle(const double* pa, const double* pb, const double* pc, const double* pd) const noexcept;
        double insphere(const double* pa,
                        const double* pb,
                        const double* pc,
                        const double* pd,
                        const double* pe) const noexcept;

    private:
        double m_splitter     = 134217729.0; // 2^27 + 1 (IEEE-754 binary64)
        double m_epsilon      = 1.1102230246251565e-16; // 2^-53
        double m_resulterrbound = 0.0;
        double m_ccwerrboundA = 0.0;
        double m_o3derrboundA = 0.0;
        double m_iccerrboundA = 0.0;
        double m_isperrboundA = 0.0;
    };
} // namespace MxMesh
