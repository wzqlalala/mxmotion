"""频率卡与实际保留阶数回归。测试只改临时副本，原始工作台导出文件保持不变。"""
import argparse
import csv
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_flex_deck import check, check_frequency_card


class FrequencyCards(unittest.TestCase):
    folder = None

    def test_requested_modes_and_upper_limit(self):
        check_frequency_card([["4"]], 4, None, None)
        check_frequency_card([["4", "", "1200"]], 4, None, 1200.)
        check_frequency_card([["4", "", "1.2000000001E+03"]], 4, None, 1200.)

    def test_reject_mismatched_cards(self):
        for value in ("3,,1200", "4", "4,,", "4,1,1200", "4,,1200,3", "4,,1199",
                      "4,,nan", "4,,inf", "4,,0", "4,,-1"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                check_frequency_card([value.split(",")], 4, None, 1200.)
        with self.assertRaises(ValueError):
            check_frequency_card([["4", "", "1200"]], 4, None, None)
        with self.assertRaises(ValueError):
            check_frequency_card([["4", "", "1200"]], 4, 1., 1200.)

    def test_rejected_empty_and_duplicate_requests(self):
        for rows in ([], [[]], [["4"], ["4"]]):
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                check_frequency_card(rows, 4, None, None)

    def test_filter_frequencies_and_vectors_together(self):
        if self.folder is None:
            self.skipTest("需指定工作台专项导出目录")
        files = {ext: (self.folder / ("beam-modes." + ext)).read_text(encoding="utf-8-sig")
                 for ext in ("inp", "bdf", "csv", "txt")}
        self.assertIn("\n4,,1200\n", files["inp"])
        self.assertIn("1.200000000E+03", files["bdf"])
        # 在 100 Hz 以下只应保留前两阶。频率和节点表都相应截取。
        with tempfile.TemporaryDirectory() as tmp:
            target = Path(tmp)
            with (target / "beam-modes.csv").open("w", encoding="utf-8", newline="") as f:
                rows = csv.DictReader(files["csv"].splitlines())
                writer = csv.DictWriter(f, fieldnames=rows.fieldnames)
                writer.writeheader()
                writer.writerows(row for row in rows if int(row["mode"]) <= 2)
            (target / "beam-modes.txt").write_text("\n".join(files["txt"].splitlines()[:2]), encoding="utf-8")
            for cutoff in (100, 5):
                (target / "beam-modes.inp").write_text(
                    files["inp"].replace("\n4,,1200\n", f"\n4,,{cutoff}\n"), encoding="utf-8")
                (target / "beam-modes.bdf").write_text(
                    files["bdf"].replace("1.200000000E+03", f"{cutoff:.9E}"), encoding="utf-8")
                if cutoff == 100:
                    self.assertEqual(check(target, "beam-modes"), [])
                else:
                    with self.assertRaisesRegex(ValueError, "没有可核对的实模态"):
                        check(target, "beam-modes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path, help="含 beam-modes 四份文件的专项回归目录")
    FrequencyCards.folder = parser.parse_args().folder
    unittest.main(argv=[sys.argv[0]], verbosity=2)
