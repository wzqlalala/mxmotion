"""仅在内存中构造单位立方体及其 CSV / STL，验证包络检查器。"""
import csv
from io import BytesIO, StringIO
import struct
import unittest

from check_sweep import check_contacts, check_surface


def cube(x=0, y=0, z=0):
    points = [(x + (i & 1), y + ((i >> 1) & 1), z + (i >> 2)) for i in range(8)]
    quads = [(0, 4, 6, 2), (1, 3, 7, 5), (0, 1, 5, 4),
             (2, 6, 7, 3), (0, 2, 3, 1), (4, 5, 7, 6)]
    triangles = []
    for side, (a, b, c, d) in enumerate(quads):
        normal = [0, 0, 0]
        normal[side // 2] = 1 if side % 2 else -1
        for ids in ((a, b, c), (a, c, d)):
            triangles.append((normal, tuple(points[i] for i in ids)))
    return triangles


def reverse(face):
    normal, points = face
    return [-v for v in normal], points[::-1]


def verify(faces, sealed=False, expected=1, offset=0, positions=None):
    stl = BytesIO()
    stl.write(struct.pack("<80sI", b"MxSim.Motion", len(faces)))
    stream = StringIO()
    writer = csv.writer(stream)
    writer.writerow(["triangle_id", "a_id", "b_id", "c_id",
                     *(k+d+"_mm" for k in "abc" for d in "xyz"), "nx", "ny", "nz", "volume_mm3"])
    nodes = {}
    for i, (normal, points) in enumerate(faces, 1):
        ids = [nodes.setdefault(p, len(nodes)+1) for p in points]
        coords = [v for p in points for v in p]
        writer.writerow([i, *ids, *coords, *normal, expected])
        coords[0] += offset
        stl.write(struct.pack("<12fH", *normal, *coords, 0))
    stl.seek(0)
    stream.seek(0)
    return check_surface(stl, stream, sealed, positions)


class SweepTopology(unittest.TestCase):
    def test_disjoint_solids(self):
        result = verify(cube() + cube(2), sealed=True, expected=2)
        self.assertEqual(result[:6], (16, 24, 0, 0, 2, 2))

    def test_edge(self):
        faces = cube() + cube(1, 1)
        self.assertEqual(verify(faces, expected=2)[2:4], (1, 0))
        with self.assertRaisesRegex(ValueError, "多面共边 1"):
            verify(faces, sealed=True, expected=2)

    def test_vertex(self):
        faces = cube() + cube(1, 1, 1)
        self.assertEqual(verify(faces, expected=2)[2:4], (0, 1))
        with self.assertRaisesRegex(ValueError, "孤立角接触 1"):
            verify(faces, sealed=True, expected=2)

    def test_coordinates(self):
        header = ("id,reference_id,kind,axis,from_x_mm,from_y_mm,from_z_mm,"
                  "to_x_mm,to_y_mm,to_z_mm,cell_mm,partial,run_id\n")
        for z, data in [(0, "edge,Z,1,1,0,1,1,1"), (1, "corner,,1,1,1,1,1,1")]:
            positions = set()
            verify(cube() + cube(1, 1, z), expected=2, positions=positions)
            row = f"1,5,{data},1,0,qa\n"
            info = {"runId": "qa", "referenceBodyId": 5, "cell_mm": 1.0}
            check_contacts(StringIO(header + row), positions, info)
            for broken in ("", row + "2" + row[1:], row.replace("qa", "other"), row.replace("1,5,", "1,6,"),
                           row.replace(",1,1,1,1,0,qa", ",2,1,1,1,0,qa")):
                with self.assertRaises(ValueError):
                    check_contacts(StringIO(header + broken), positions, info)

    def test_coordinate_shift(self):
        positions = set()
        verify(cube() + cube(1, 1), expected=2, positions=positions)
        table = ("id,reference_id,kind,axis,from_x_mm,from_y_mm,from_z_mm,"
                 "to_x_mm,to_y_mm,to_z_mm,cell_mm,partial,run_id\n"
                 "1,-1,edge,Z,2,1,0,2,1,1,1,0,qa\n")
        with self.assertRaisesRegex(ValueError, "接触位置不符"):
            check_contacts(StringIO(table), positions, {})

    def test_open(self):
        with self.assertRaisesRegex(ValueError, "开边"):
            verify(cube()[:-1])

    def test_reversed_face(self):
        faces = cube()
        faces[0] = reverse(faces[0])
        with self.assertRaisesRegex(ValueError, "朝向"):
            verify(faces)

    def test_reversed_shell(self):
        with self.assertRaisesRegex(ValueError, "有向体积"):
            verify([reverse(f) for f in cube()])

    def test_bad_normal(self):
        faces = cube()
        faces[0] = ([1, 0, 0], faces[0][1])
        with self.assertRaisesRegex(ValueError, "法向"):
            verify(faces)

    def test_duplicate(self):
        with self.assertRaisesRegex(ValueError, "重复面"):
            verify(cube() + cube()[:1])

    def test_float32_collapse(self):
        with self.assertRaisesRegex(ValueError, "STL .*退化"):
            verify(cube(2**24))

    def test_welded_float32_points(self):
        with self.assertRaisesRegex(ValueError, "不同点号"):
            verify(cube() + cube(1 + 1e-9, 1, 1), expected=2)

    def test_changed_coordinate(self):
        with self.assertRaisesRegex(ValueError, "单精度坐标不符"):
            verify(cube(), offset=1e-8)

    def test_rounding(self):
        result = verify(cube(0.1), sealed=True)
        self.assertGreater(result[-1], 0)
        self.assertNotEqual(result[4], result[5])


if __name__ == "__main__":
    unittest.main()
