#ifndef MOTION_PRISM_CONTACT_GEOMETRY_H
#define MOTION_PRISM_CONTACT_GEOMETRY_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>
#include "motion/core/ApiCE.h"
#include "motion/collision/ContactGeometry.h"

namespace motion {
namespace collision {
class MotionUnionPrismFilter;

/// The complete original convex-cell candidate group for one physical contact.
/// Model-owned filters are published by copy-on-write; retaining const shared
/// snapshots avoids both mutable pose access and copying large CAD meshes.
class MotionApi MotionPrismContactGeometry : public MotionContactGeometry {
  public:
    using CellPair = std::pair<std::size_t, std::size_t>;
    struct CacheStats {
        std::size_t hits, misses, entries, capacity;
    };
    MotionPrismContactGeometry(const MotionCollisionModel* modelA,
                               std::shared_ptr<const MotionUnionPrismFilter> filterA,
                               const MotionCollisionModel* modelB,
                               std::shared_ptr<const MotionUnionPrismFilter> filterB,
                               std::vector<CellPair> pairs, bool use_cache = true);
    MotionContactGeometryResult Evaluate(
        const MotionCollisionModel* modelA, const MotionCoordsys<>& frameA,
        const MotionCollisionModel* modelB, const MotionCoordsys<>& frameB,
        const MotionVector<>& reference_world) const override;
    std::size_t GetCandidatePairCount() const { return pairs_.size(); }
    /// Exact canonical-pose/reference lookups only; disabled caches report no
    /// lookups. The bounded memo contains no body state or approximate poses.
    CacheStats GetCacheStats() const;

  private:
    using CacheKey = std::array<std::uint64_t, 17>;
    struct CacheEntry {
        CacheKey key;
        MotionContactGeometryResult result;
    };
    MotionContactGeometryResult EvaluateCanonicalUncached(
        const MotionCoordsys<>& first, const MotionCoordsys<>& second,
        const MotionVector<>& reference_world) const;
    static CacheKey MakeCacheKey(const MotionCoordsys<>& first, const MotionCoordsys<>& second,
                                 const MotionVector<>& reference_world);
    static const std::size_t kCacheCapacity = 64;
    const MotionCollisionModel* modelA_;
    const MotionCollisionModel* modelB_;
    std::shared_ptr<const MotionUnionPrismFilter> filterA_, filterB_;
    std::vector<CellPair> pairs_;
    // Local vertices belong to immutable COW snapshots. Cache their exact
    // validity, but preserve malformed-cell failure at Evaluate rather than
    // making construction introduce a new exception contract.
    std::vector<bool> valid_pairs_;
    bool use_cache_;
    mutable std::mutex cache_mutex_;
    mutable std::vector<CacheEntry> cache_;
    mutable std::size_t next_cache_slot_ = 0;
    mutable std::size_t cache_hits_ = 0, cache_misses_ = 0;
};
}  // namespace collision
}  // namespace motion
#endif
