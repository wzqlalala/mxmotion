# ============================================================
# 后处理二次开发命令（JSON 传参，经 executeAPIJson/executeAPIJsonRet 调 C++ API_ 族）
# 完整使用说明（参数表/示例/注意事项）：doc/Python批量后处理命令使用说明.md
# 用法（由 CommandMech.py 注入 builtins，命令行/脚本直接调用，无需 import）：
#   openResultFiles(["D:/data/result.mxdb"])
#   listResultVariables()
#   exportModalAll("D:/out/modal")
# ============================================================
import ctypes
import json


# callAPI：同步调用任意已注册 API 并返回结果信封 dict：
#   {"success": bool, "error": str(仅失败时), "result": <handler 返回的 JSON 值或字符串>}
# 示例：r = callAPI("API_Result_ListVariables")
# fireAPI：异步发命令不等待（无返回值；交互命令行逐条执行时用 callAPI 保顺序）
def callAPI(apiKey, **kwargs):
    raw = _mw.executeAPIJsonRet(apiKey.encode('utf-8'), json.dumps(kwargs).encode('utf-8'))
    if raw is None:
        return {"success": False, "error": "executeAPIJsonRet no return"}
    return json.loads(raw.decode('utf-8'))


def fireAPI(apiKey, **kwargs):
    _mw.executeAPIJson(apiKey.encode('utf-8'), json.dumps(kwargs).encode('utf-8'))


# 导出当前激活后处理数据库中指定变量的文本数据
# 示例：exportPostVariableToText("Displacement", "Magnitude", "D:/output/disp.txt")
# 参数说明：
#   variableName - 变量名，如 "Displacement"、"Stress" 等
#   componentName - 分量名，如 "X"、"Y"、"Z"、"Magnitude"
#   filePath - 输出文本文件路径，内容格式为每行 "ID value"
def exportPostVariableToText(variableName, componentName, filePath):
    _mw.exportPostVariableToText(
        variableName.encode('utf-8'),
        componentName.encode('utf-8'),
        filePath.encode('utf-8')
    )


# 打开结果文件（files=路径列表）；完成后才可执行其余后处理命令（callAPI 同步等待导入完成）
# 示例：openResultFiles(["D:/data/result.mxdb"])
def openResultFiles(files):
    return callAPI("API_Result_OpenFiles", files=files)


# 列出当前结果的工况/帧(时间或频率)/变量/分量/层清单
# 示例：listResultVariables()
def listResultVariables(**kwargs):
    return callAPI("API_Result_ListVariables", **kwargs)


# 批量查询节点/单元数值。variable 必填；frame/frames、component、layer、complex、
# nodes/elements、outputCsv 可选。示例：
#   queryValues("Displacement", nodes=[1,2,3], frames=[1,5,10])
def queryValues(variable, **kwargs):
    return callAPI("API_Result_QueryValues", variable=variable, **kwargs)


# 功能1：批量输出模态工况各阶频率的云图+动画
# 示例：exportModalAll("D:/out/modal", caseName="模态工况1", variable="Displacement", videoFormat="mp4")
def exportModalAll(outputDir, **kwargs):
    return callAPI("API_Cloud_ExportModal", outputDir=outputDir, **kwargs)


# 功能2：批量提取节点/单元变量时间历程曲线并落图（可选 csvPath 导出数据）
# 示例：extractCurves([101,102], "Stress", component="Mag", csvPath="D:/out/s.csv")
def extractCurves(ids, variable, **kwargs):
    return callAPI("API_Curve_ExtractBatch", ids=ids, variable=variable, **kwargs)


# 功能3：批量输出多工况变量云图（含最大/最小值位置，汇总 CSV）
# 示例：exportCaseClouds("D:/out/clouds", variables=["Displacement","Stress"])
def exportCaseClouds(outputDir, variables, **kwargs):
    return callAPI("API_Cloud_ExportCases", outputDir=outputDir, variables=variables, **kwargs)


# 功能4：多工况同变量多窗口同步视图
# 示例：createCaseViewMatrix(["工况1","工况2"], "Displacement")
def createCaseViewMatrix(cases, variable, **kwargs):
    return callAPI("API_View_CreateCaseMatrix", cases=cases, variable=variable, **kwargs)


# 由 CommandMech.py 在加载时注入
_mw = None


def _set_mw(mw):
    """设置 ctypes 库句柄（由 CommandMech.py 调用）"""
    global _mw
    _mw = mw
    # 本模块专用的 C ABI 入口在此声明签名；通用入口 executeAPIJson/executeAPIJsonRet
    # 的签名由 CommandMech.py 统一声明
    mw.exportPostVariableToText.argtypes = [ctypes.c_char_p, ctypes.c_char_p,
                                            ctypes.c_char_p]
    mw.exportPostVariableToText.restype = None
