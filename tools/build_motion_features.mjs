// 由功能清单工具调用。重建无宏工作簿，在导出和重新打开后核对公式及单元格。
import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { homedir } from "node:os";
import { join } from "node:path";
import { pathToFileURL } from "node:url";
import { readFileSync } from "node:fs";

// 优先使用普通 Node 包路径，也可使用已配置的工作区运行环境。
const require = createRequire(import.meta.url);
const runtime = join(homedir(), ".cache", "codex-runtimes", "codex-primary-runtime", "dependencies", "node");
const pkg = require.resolve("@oai/artifact-tool", { paths: [process.cwd(), runtime] });
const { FileBlob, SpreadsheetFile, Workbook } = await import(pathToFileURL(pkg).href);
const { features, overview, notes, info, priorities, stamp } = JSON.parse(readFileSync(0, "utf8").trim());
const file = process.argv[2];
const book = Workbook.create({ defaultFont: "Helvetica Neue" });
const index = book.worksheets.add("模块总览");
const list = book.worksheets.add("功能明细");
const navy = "#193B55", ink = "#20364A", muted = "#486378", teal = "#09665E";
const blue = "#155B86", paper = "#F0F5F8", rule = "#C1D2DE", entry = "#E1F2F8";
const colors = ["#09665E", "#92530B", "#245790", "#50549A", "#876A15", "#8C4C17", "#566677"];
const fills = ["#E6F4F0", "#FFF2D9", "#E7F2FC", "#F0EEFC", "#F9F2D8", "#FBECDD", "#EBEFF2"];
const font = (color, bold = false, size = 10) => ({ name: "Microsoft YaHei", size, bold, color });
const total = overview.length + 4;
const modules = overview.slice(1, -1);
const firstBatch = features.length + 2;
const end = firstBatch + 31;
const capacity = Math.max(2048, end + 512);
for (const sheet of [index, list]) {
  sheet.showGridLines = false;
  sheet.printLayout = { ...sheet.printLayout, orientation: "landscape", fitToPage: true, fitToWidth: 1, fitToHeight: 0 };
}
const widths = (sheet, sizes) => sizes.forEach((px, col) => { sheet.getCell(0, col).format.columnWidthPx = px; });
function heading(range) {
  range.format = { fill: navy, font: font("#FFFFFF", true), rowHeightPx: 33, verticalAlignment: "center" };
}
function choose(col, values, title) {
  list.getRange(col + "2:" + col + capacity).dataValidation = {
    rule: { type: "list", values }, inCellDropDown: true, ignoreBlanks: true,
    errorAlert: { title: title + "无效", message: "请从下拉列表中选择" + title + "。", show: true, style: "stop" },
  };
}

// 录入区属于同一张 Excel 表。空白行没有状态，不会混入统计。
const sizes = [111, 125, 142, 187, 98, 330, 238, 278, 125, 190, 95, 116, 359];
const blank = () => Array(features[0].length).fill(null);
const rows = [features[0], blank(), ...features.slice(1), ...Array.from({ length: 32 }, blank)];
const address = "A1:M" + end;
const area = list.getRange(address);
area.values = rows.map(row => row.map(x => x === "" ? null : x));
const table = list.tables.add(address, true, "MotionFeatures");
table.style = "TableStyleLight1";
table.showFilterButton = true;
table.showBandedRows = false;
area.format = { font: font(ink), verticalAlignment: "center", wrapText: true };
widths(list, sizes);
list.getRange("A2:M" + end).setNumberFormat("@");
const measure = text => Array.from(text).reduce((sum, c) => sum + (c.charCodeAt(0) < 128 ? 7.8 : 14.4), 0);
for (let i = 1; i < rows.length; i++) {
  const lines = Math.max(...rows[i].map((val, col) =>
    (val || "").split("\n").reduce((sum, p) => sum + Math.max(1, Math.ceil(measure(p) / (sizes[col] - 18))), 0)));
  const row = area.getRow(i);
  row.format.rowHeightPx = Math.min(495, Math.max(39, lines * 21 + 12));
  if (i % 2) row.format.fill = paper;
}
for (const col of "AEIKL") list.getRange(col + "2:" + col + end).format.horizontalAlignment = "center";
list.getRange("A2:A" + end).format.font = font(muted);
list.getRange("D2:D" + end).format.font = font(navy, true);
list.getRange("I2:I" + end).format.font = font(muted);
list.getRange("J2:J" + end).format.font = font(blue);
list.getRange("K2:L" + end).format.font = font(blue);
heading(area.getRow(0));
list.getRange("J1:M1").format.fill = teal;
for (const i of [2, firstBatch]) {
  list.getRange("B" + i + ":F" + i).format = { fill: entry,
    borders: { bottom: { style: "thin", color: "#9EC4D7" } } };
}
choose("B", modules.map(row => row[0]), "一级模块");
choose("E", notes.map(row => row[0]), "状态");
choose("K", priorities, "优先级");
for (const [i, [label]] of notes.entries()) {
  list.getRange("E2:E" + end).conditionalFormats.addCustom('=$E2="' + label + '"',
    { font: { color: colors[i], bold: true }, fill: fills[i] });
}
list.freezePanes.freezeRows(1);
list.freezePanes.freezeColumns(4);
book.names.addRange("新增功能", "'功能明细'!$B$2");
book.names.addRange("批量新增", "'功能明细'!$B$" + firstBatch);

widths(index, [21, 148, 81, 81, 81, 81, 81, 81, 81, 79, 490, 20]);
index.tabColor = teal;
list.tabColor = blue;
index.getRange("B2:K" + (total + 14)).format = { font: font(ink), verticalAlignment: "center", rowHeightPx: 27 };
index.getRange("A1").format.rowHeightPx = 12;
index.getRange("B2").values = [["MxSim.Motion 功能列表"]];
index.getRange("B2:K2").format = {
  font: font(navy, true, 14), rowHeightPx: 38, verticalAlignment: "center",
  borders: { bottom: { style: "medium", color: teal } },
};
index.getRange("B3").values = [[info]];
index.getRange("B3:K3").format.font = font(muted);
index.getRange("B4:K4").format.rowHeightPx = 34;
// 从已录内容计算下一空行，避免连续点击时覆盖第一笔录入。
const used = "COUNTA(MotionFeatures[一级模块])";
const hasInput = "COUNTA('功能明细'!$A$2:$M$2)";
const jump = (cell, dest, label) => {
  index.getRange(cell).formulas = [['=HYPERLINK("#\'功能明细\'!' + dest + ',"' + label + '")']];
  index.getRange(cell).format.font = { ...font(blue, true), underline: "single" };
};
jump("B4", 'B"&IF(' + hasInput + '=0,2,' + used + '+2)', "新增功能");
jump("C4", 'B"&(' + used + '+IF(' + hasInput + '=0,3,2))', "批量新增");
jump("D4", 'A1"', "查改明细");
index.getRange("E4").values = [["新增从 B 列填到 F 列，编码留空。保存并关闭后，双击 tools 文件夹中的“同步功能列表”。"]];
index.getRange("E4:K4").format.font = font(muted);
index.getRange("B5:K5").values = [overview[0]];
heading(index.getRange("B5:K5"));
index.getRange("B6:B" + (total-1)).values = modules.map(row => [row[0]]);
index.getRange("K6:K" + (total-1)).values = modules.map(row => [row.at(-1)]);
index.getRange("B6:B" + (total-1)).format.font = font(navy, true);
for (const [i, col] of Array.from("CDEFGHI").entries()) {
  let expr = "=COUNTIFS(MotionFeatures[一级模块],$B6,MotionFeatures[状态]," + col + "$5)";
  // 新增时可暂不选状态。仅把已有名称、未分配编码的草稿计入未规划。
  if (notes[i][0] === "未规划") {
    expr += '+COUNTIFS(MotionFeatures[一级模块],$B6,MotionFeatures[三级功能],"<>",MotionFeatures[状态],"",MotionFeatures[功能编码],"")';
  }
  index.getRange(col + "6").formulas = [[expr]];
  const block = index.getRange(col + "6:" + col + (total-1));
  block.fillDown();
  block.format.font = font(colors[i]);
}
index.getRange("J6").formulas = [["=SUM(C6:I6)"]];
index.getRange("J6:J" + (total-1)).fillDown();
for (let row = 6; row < total; row += 2) index.getRange("B" + row + ":K" + row).format.fill = paper;
index.getRange("B" + total).values = [["总计"]];
for (const c of "CDEFGHIJ") index.getRange(c + total).formulas = [["=SUM(" + c + "6:" + c + (total-1) + ")"]];
index.getRange("B" + total + ":K" + total).format = {
  font: font(navy, true), fill: "#DEEBEF", rowHeightPx: 31, verticalAlignment: "center",
  borders: { top: { style: "thin", color: rule } },
};
index.getRange("C5:J" + total).format.horizontalAlignment = "center";
index.getRange("C6:J" + total).setNumberFormat("0");
const help = total + 2;
index.getRange("B" + help).values = [["状态与维护说明"]];
index.getRange("B" + help + ":K" + help).format = {
  font: font(navy, true, 11), borders: { bottom: { style: "thin", color: rule } },
};
const guide = [...notes,
  ["查找需求", "在功能明细的 E 列筛选“未规划”。J 至 M 列记录来源、优先级、目标版本和验收要点。优先级和版本未定时留空。"],
  ["新增或修改", "先清除筛选。新增填写模块、二级功能、三级功能和说明，状态留空时按未规划登记。修改原行请保留编码。"],
  ["同步清单", "保存并关闭 Excel，在仓库 tools 文件夹双击“同步功能列表.cmd”。新条目将自动分配编码，同时更新两份清单。"],
  ["评估范围", "客户问题延伸和评估建议供评审使用。未规划项的手册依据说明已有能力或限制。总计包含所有状态。"]];
index.getRange("B" + (help+1) + ":C" + (help+guide.length)).values = guide;
guide.forEach((_, i) => { index.getRange("B" + (help+i+1)).format.font = font(colors[i] || blue, true); });
const marker = help + guide.length + 2;
index.getRange("B" + marker + ":D" + marker).values = [stamp];
index.getRange(marker + ":" + marker).format.rowHidden = true;
index.freezePanes.freezeRows(5);
book.recalculate();

function verify(wb) {
  const s = wb.worksheets.getItem("模块总览");
  assert.deepEqual(s.getRange("C6:J" + total).values, overview.slice(1).map(row => row.slice(1, -1)), "统计公式与明细不符");
  assert.deepEqual(s.getRange("B4:D4").values[0], ["新增功能", "批量新增", "查改明细"]);
  const data = wb.worksheets.getItem("功能明细");
  assert.equal(data.tables.items.length, 1);
  for (const n of [0, 2, Math.floor(rows.length / 2), firstBatch - 2]) {
    const v = data.getRangeByIndexes(n, 0, 1, rows[0].length).values[0].map(x => x ?? "");
    assert.deepEqual(v, rows[n], "明细回读有误");
  }
}
verify(book);
await (await SpreadsheetFile.exportXlsx(book)).save(file);
const imported = await SpreadsheetFile.importXlsx(await FileBlob.load(file));
verify(imported);
