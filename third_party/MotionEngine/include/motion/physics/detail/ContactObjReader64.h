#ifndef MOTION_DETAIL_CONTACT_OBJ_READER_64_H
#define MOTION_DETAIL_CONTACT_OBJ_READER_64_H

#include <string>
#include <vector>

namespace motion {
namespace detail {

/// Private contact-only OBJ reader. Coordinates remain double until the
/// collision builder recenters them. Output is a zero-based triangle soup;
/// outputs are unchanged on failure. OBJ triangulation/index/path handling
/// comes from the bundled tinyobj loader, isolated from its default float ABI.
/// General TriangleMeshSoup/Connected, rendering and utility OBJ loaders retain
/// their existing precision contract; this bridge does not change them.
bool ReadContactObj64(const std::string& filename,
                      std::vector<double>& vertices,
                      std::vector<int>& indices);

}  // namespace detail
}  // namespace motion

#endif
