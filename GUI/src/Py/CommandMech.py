#-------关联C++库---------------
# 单一脚本同时支持 Debug（MechMainWindowd）与 Release（MechMainWindow）：
# 优先取已加载的 Debug 库，未加载则取 Release 库
import builtins
import ctypes
import json
import platform
from ctypes import *
from pathlib import Path

system = platform.system()
bin_dir = Path(__file__).parent
lib_dir = bin_dir

if system == "Windows":
    pre = ""
    suff = ".dll"
else:
    lib_dir = bin_dir
    pre = "lib"
    suff = ".so"

mw = None
_lib_candidates = [pre + "MechMainWindowd" + suff, pre + "MechMainWindow" + suff]

if system == "Windows":
    # 主库已被主程序加载，通过 GetModuleHandleA 获取已加载模块句柄（Debug/Release 自适应）
    for libname in _lib_candidates:
        h = ctypes.windll.kernel32.GetModuleHandleA(libname.encode('utf-8'))
        if h:
            mw = ctypes.CDLL(libname)
            break
    if mw is None:
        raise OSError(f"MechMainWindow library not loaded (tried {_lib_candidates})")
else:
    for libname in _lib_candidates:
        libpath = lib_dir / libname
        if libpath.exists():
            mw = ctypes.cdll.LoadLibrary(str(libpath))
            break
    if mw is None:
        raise OSError(f"MechMainWindow library not found (tried {_lib_candidates})")
#---------------------------------

# 后处理命令从子模块导入
from commands.post import (callAPI, fireAPI, openResultFiles, listResultVariables,
                           queryValues, exportModalAll, extractCurves, exportCaseClouds,
                           createCaseViewMatrix, exportPostVariableToText,
                           _set_mw as _post_set_mw)
_post_set_mw(mw)


def listToString(temp):

    strvalList = None
    if len(temp) == 1:
        strvalList = str(temp[0])
        strvalList = bytes(strvalList, encoding='utf-8')
    elif len(temp) > 1:
        strvalList = ','.join(map(str, temp))
        strvalList = bytes(strvalList, encoding='utf-8')

    return strvalList


def getString(temp):

    String = None
    if temp is None:
        String = None
    else:
        String = bytes(temp, encoding='utf-8')

    return String

def startSolver():
    mw.startSolver()


# 将 startSolver 注入 builtins，确保 PyRun_SimpleString 执行时能在全局命名空间找到
def createCube(x, y, z, length, width, height):
    mw.createCube(x, y, z, length, width, height)


def createCylinder(x, y, z, radius, height):
    mw.createCylinder(x, y, z, radius, height)


def createSphere(x, y, z, radius):
    mw.createSphere(x, y, z, radius)


def createCone(x, y, z, radius, height):
    mw.createCone(x, y, z, radius, height)


def createTorus(x, y, z, bigRadius, smallRadius):
    mw.createTorus(x, y, z, bigRadius, smallRadius)


def createFrustum(x, y, z, bottomRadius, topRadius, height):
    mw.createFrustum(x, y, z, bottomRadius, topRadius, height)

def importGeoFile(filePath):
    mw.importGeoFile(filePath.encode('utf-8'))

def meshGenerate(dim,meshType,meshSize,meshOrder):
    mw.meshGenerate(dim,meshType,meshSize,meshOrder)
    
def directModelingOffsetFace(faceIds, distance):
    mw.directModelingOffsetFace(faceIds.encode('utf-8'),distance)
    
def directModelingReplaceFace(sourceFaceIds, targetFaceIds,offset):
    mw.directModelingReplaceFace(sourceFaceIds.encode('utf-8'),targetFaceIds.encode('utf-8'),offset)
    
def directModelingRotateFace(faceIds, angle):
    mw.directModelingRotateFace(faceIds,angle)
    
def directModelingResizeFillet(elementIds, elementType,radius):
    mw.directModelingResizeFillet(elementIds.encode('utf-8'),elementType.encode('utf-8'),radius)


# 为所有 C ABI 接口声明签名，避免 ctypes 使用隐式 int 参数/返回值规则。
mw.startSolver.argtypes = []
mw.startSolver.restype = None

mw.importGeoFile.argtypes = [ctypes.c_char_p]
mw.importGeoFile.restype = None

# 显式声明 ctypes 参数/返回类型，避免 float 传参 ABI 错位
mw.createCube.argtypes = [ctypes.c_float, ctypes.c_float, ctypes.c_float,
                          ctypes.c_float, ctypes.c_float, ctypes.c_float]
mw.createCube.restype = None

mw.createCylinder.argtypes = [ctypes.c_float, ctypes.c_float, ctypes.c_float,
                              ctypes.c_float, ctypes.c_float]
mw.createCylinder.restype = None

mw.createSphere.argtypes = [ctypes.c_float, ctypes.c_float, ctypes.c_float,
                            ctypes.c_float]
mw.createSphere.restype = None

mw.createCone.argtypes = [ctypes.c_float, ctypes.c_float, ctypes.c_float,
                        ctypes.c_float, ctypes.c_float]
mw.createCone.restype = None

mw.createTorus.argtypes = [ctypes.c_float, ctypes.c_float, ctypes.c_float,
                           ctypes.c_float, ctypes.c_float]
mw.createTorus.restype = None

mw.createFrustum.argtypes = [ctypes.c_float, ctypes.c_float, ctypes.c_float,
                             ctypes.c_float, ctypes.c_float, ctypes.c_float]
mw.createFrustum.restype = None

mw.meshGenerate.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_float,
                             ctypes.c_int]
mw.meshGenerate.restype = None

mw.directModelingOffsetFace.argtypes=[ctypes.c_char_p,ctypes.c_float]
mw.directModelingOffsetFace.restype=None

mw.directModelingReplaceFace.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_float]
mw.directModelingReplaceFace.restype = None

mw.directModelingRotateFace.argtypes = [ctypes.c_int, ctypes.c_float]
mw.directModelingRotateFace.restype = None

mw.directModelingResizeFillet.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_float]
mw.directModelingResizeFillet.restype = None

# 通用 JSON API 入口（executeAPIJsonRet 返回静态缓冲指针，调用后须立即解码）
mw.executeAPIJson.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
mw.executeAPIJson.restype = None

mw.executeAPIJsonRet.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
mw.executeAPIJsonRet.restype = ctypes.c_char_p


# 将函数注入 builtins，确保 PyRun_SimpleString 执行时能在全局命名空间找到
builtins.startSolver = startSolver
builtins.exportPostVariableToText = exportPostVariableToText
builtins.createCube = createCube
builtins.createCylinder = createCylinder
builtins.createSphere = createSphere
builtins.createCone = createCone
builtins.createTorus = createTorus
builtins.createFrustum = createFrustum
builtins.importGeoFile = importGeoFile
builtins.meshGenerate=meshGenerate
builtins.directModelingOffsetFace = directModelingOffsetFace
builtins.directModelingReplaceFace = directModelingReplaceFace
builtins.directModelingRotateFace = directModelingRotateFace
builtins.directModelingResizeFillet = directModelingResizeFillet
builtins.callAPI = callAPI
builtins.fireAPI = fireAPI
builtins.openResultFiles = openResultFiles
builtins.listResultVariables = listResultVariables
builtins.queryValues = queryValues
builtins.exportModalAll = exportModalAll
builtins.extractCurves = extractCurves
builtins.exportCaseClouds = exportCaseClouds
builtins.createCaseViewMatrix = createCaseViewMatrix
