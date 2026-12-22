# MxGeoMeshRender 几何 · 网格 · 渲染源码包

MxGeoMeshRender 是从 MxSim 新一代桌面平台中独立剥离出来的三维几何、草图约束、有限元网格剖分与 GPU 渲染视口源码。它**不包含多体动力学、机电液、求解器、许可证与智能助手**等模块，可以直接嵌入其他 Qt 桌面程序，作为 CAD/CAE 前处理的底座使用。

包内自带一个演示查看器 `MxGeoMeshViewer`，覆盖模型导入、参数化基本体、并行网格剖分、显示模式、剖切、拾取和导出等常用流程，可当作集成范例直接阅读。

![几何渲染](docs/images/01_geometry.png)

| 网格显示 | 剖切与单元质量云图 |
| --- | --- |
| ![网格](docs/images/02_mesh.png) | ![剖切](docs/images/03_section_quality.png) |

---

## 1. 模块组成

| 静态库 | 目录 | 职责 | 主要依赖 |
| --- | --- | --- | --- |
| `MxFoundation` | `src/Foundation` | 撤销栈、约束协议类型、界面基础控件、后台任务进度窗 `MxAsyncTaskRunner` | Qt、QtADS、Eigen |
| `MxGeoKernel` | `src/GeoKernel` | 享元装配文档、STEP/IGES/STL/OBJ/glTF/BREP 交换、参数化基本体、布尔、倒角圆角抽壳、拉伸旋转打孔特征、测量、质量属性、干涉检查 | OpenCASCADE 7.9 |
| `MxGcsSolver` | `src/GcsSolver` | 自研二维/三维几何约束求解，含自由度分析与过约束定位 | Eigen |
| `MxSketch` | `src/Sketch` | 草图文档，图元与尺寸约束，草图转面、拉伸、旋转成实体 | MxGcsSolver、MxGeoKernel |
| `MxMeshKernel` | `src/MeshKernel` | 自研无状态网格剖分：表面三角/四边形、约束 Delaunay 四面体、Tet10 二阶曲边解缠、劣质单元修复、RBE2/RBE3、INP 导出 | MxGeoKernel |
| `MxRenderBgfx` | `src/RenderBgfx` | bgfx 多视口渲染：D3D11、加权顺序无关半透明、实例化、GPU 子拓扑拾取、剖切、坐标轴、变换手柄、草图交互 | bgfx、上述全部 |

依赖关系：

```
MxRenderBgfx ──┬── MxSketch ──┬── MxGcsSolver ── MxFoundation
               │              └── MxGeoKernel
               ├── MxMeshKernel ── MxGeoKernel
               └── MxFoundation
```

CMake 提供汇总目标 `MxGeoMeshRender::All`，业务程序链接它即可获得全部能力。

---

## 2. 目录结构

```
MxGeoMeshRender/
├── README.md                 本文档
├── CMakeLists.txt            独立工程
├── build.cmd                 Windows 一键编译
├── cmake/                    bgfx 编译、Win7 兼容补丁、离线着色器编译
├── shaders/                  15 个 bgfx 着色器源码，编译期生成头文件
├── resources/                视口水印与基础控件图标，需编入可执行程序
├── src/                      参与编译的全部源码
├── examples/demo_viewer/     演示查看器
├── reference/workbench_ui/   几何、草图、网格工作台的界面代码，仅供参考，不参与编译
└── docs/images/              文档插图
```

---

## 3. 环境要求

| 项目 | 要求 |
| --- | --- |
| 操作系统 | Windows 10/11 x64。Windows 7 需要另行替换兼容版 TBB 与系统运行库，本包未附带 |
| 编译器 | Visual Studio 2019 或 2022，勾选“使用 C++ 的桌面开发” |
| CMake | 3.21 及以上 |
| 生成器 | 推荐 Ninja；没有 Ninja 时 `build.cmd` 自动改用 NMake |
| 显卡 | 支持 Direct3D 11；无独显的虚拟机会自动走 WARP 软件光栅 |

第三方依赖统一放在 `third_party/sdk`，随包另附 `MxGeoMeshRender_ThirdParty_SDK_win64.zip`：

| 目录 | 版本 | 许可 |
| --- | --- | --- |
| `Qt` | 5.15.2 | LGPL v3 |
| `QtAdvancedDocking` | 4.4.1 | LGPL v2.1 |
| `OpenCASCADE_1` | 7.9.1 | LGPL v2.1 含例外条款 |
| `oneTBB` | 2022.1 | Apache 2.0 |
| `FreeType` | 2.10.4 | FreeType 许可 |
| `eigen` | 3.4.0 | MPL 2.0，工程已强制 `EIGEN_MPL2_ONLY` |
| `bgfx_sdk` | bx / bimg / bgfx 源码 | BSD 2-Clause |

---

## 4. 快速开始

1. 解压源码包，得到 `MxGeoMeshRender` 目录。
2. 把 `MxGeoMeshRender_ThirdParty_SDK_win64.zip` 放到 `MxGeoMeshRender` 目录下或其上一级目录。
3. 双击或在命令行运行 `build.cmd`。脚本会自动解压 SDK、查找 Visual Studio、配置并编译。
4. 运行 `build\bin\MxGeoMeshViewer.exe`，默认加载内置行星齿轮减速器示例。

自检命令，用于确认编译和显卡环境正常：

```bat
build\bin\MxGeoMeshViewer.exe --self-test build\self_test
```

正常时 `build\self_test\self_test_report.txt` 末行为 `SUMMARY: 0 FAIL`，同目录生成三张截图和一个回读用的 STEP 文件。

直接打开模型：

```bat
build\bin\MxGeoMeshViewer.exe D:\models\part.step
```

### 手动配置

已有 Qt、OpenCASCADE 等依赖时，可以不用随包 SDK，逐项指定路径：

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DMX_QT_ROOT=D:/Qt/5.15.2/msvc2019_64 ^
  -DMX_QTADS_ROOT=D:/sdk/QtADS ^
  -DMX_OCCT_ROOT=D:/sdk/occt-7.9.1 ^
  -DMX_TBB_ROOT=D:/sdk/oneTBB ^
  -DMX_FT_ROOT=D:/sdk/freetype ^
  -DMX_EIGEN_DIR=D:/sdk/eigen-3.4.0 ^
  -DMX_BGFX_SDK_DIR=D:/sdk/bgfx_sdk
cmake --build build
```

| 变量 | 环境变量同名 | 默认值 |
| --- | --- | --- |
| `MX_THIRDPARTY_ROOT` | 是 | `third_party/sdk` |
| `MX_QT_ROOT` | 是 | `${MX_THIRDPARTY_ROOT}/Qt` |
| `MX_QTADS_ROOT` | 是 | `${MX_THIRDPARTY_ROOT}/QtAdvancedDocking` |
| `MX_OCCT_ROOT` | 是 | `${MX_THIRDPARTY_ROOT}/OpenCASCADE_1` |
| `MX_TBB_ROOT` | 是 | `${MX_THIRDPARTY_ROOT}/oneTBB` |
| `MX_FT_ROOT` | 是 | `${MX_THIRDPARTY_ROOT}/FreeType` |
| `MX_EIGEN_DIR` | 是 | `${MX_THIRDPARTY_ROOT}/eigen` |
| `MX_BGFX_SDK_DIR` | 是 | `${MX_THIRDPARTY_ROOT}/bgfx_sdk` |
| `MXGMR_BUILD_DEMO` | 否 | `ON`，关闭后只编译静态库 |

`cmake --install build --prefix D:/out` 会安装静态库、头文件、生成的着色器头和资源，供不使用 CMake 子目录方式的工程引用。

---

## 5. 集成到自己的程序

### 5.1 CMake

```cmake
add_subdirectory(third/MxGeoMeshRender)

add_executable(MyApp WIN32 main.cpp MainWindow.cpp ${MXGMR_RESOURCE_QRC})
set_target_properties(MyApp PROPERTIES AUTOMOC ON AUTORCC ON)
target_link_libraries(MyApp PRIVATE MxGeoMeshRender::All)
mxgmr_deploy_runtime(MyApp)   # 复制 Qt、QtADS、OpenCASCADE、TBB、FreeType 运行库
```

`MXGMR_RESOURCE_QRC` 指向 `resources/mxgmr_resources.qrc`，必须编入**可执行程序**。缺少它不会崩溃，但视口水印和部分控件图标不显示。

### 5.2 最小代码

```cpp
#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshEngine.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"

class MainWindow : public QMainWindow
{
public:
    MainWindow()
    {
        // 1. 先初始化渲染上下文，再创建任何视口
        MxRender::MxBgfxContext::instance().initialize();

        // 2. 网格由宿主持有，视口只读指针
        m_sel.prototypeMeshes = &m_protoMeshes;
        m_sel.instanceMeshes  = &m_instMeshes;

        m_view = new MxRender::MxBgfxViewport(QStringLiteral("主视图"), this);
        m_view->setDocument(&m_doc);
        m_view->setSharedSelection(&m_sel);
        setCentralWidget(m_view);
    }

    void openStep(const QString& path)
    {
        QString err;
        if (!m_doc.importCadFile(path, err))
            return;
        m_protoMeshes.clear();
        MxRender::MxBgfxContext::instance().syncDocumentGpuCache(m_doc);   // 文档几何变化后必须调用
        m_view->fitAll();
    }

    void meshAll()
    {
        MxMesh::MeshSizingConfig cfg;
        cfg.autoScalePerPrototype = true;   // 按零件尺度自动选尺寸
        QString err;
        MxMesh::MxMeshEngine::generateAssemblyMeshesParallel(m_doc, cfg, m_protoMeshes, err);
        MxRender::MxBgfxContext::instance().requestFrame();
    }

private:
    MxGeo::MxAssemblyDocument m_doc;
    MxRender::SceneSelectionState m_sel;
    std::unordered_map<uint32_t, MxMesh::PartMeshData> m_protoMeshes, m_instMeshes;
    MxRender::MxBgfxViewport* m_view = nullptr;
};

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    int rc = 0;
    {
        MainWindow w;
        w.show();
        rc = app.exec();
    }
    MxRender::MxBgfxContext::instance().shutdown();   // 所有视口销毁后再释放
    return rc;
}
```

### 5.3 必须遵守的约定

| 约定 | 原因 |
| --- | --- |
| 创建第一个视口前调用 `MxBgfxContext::instance().initialize()` | 渲染设备与着色器在此创建 |
| 所有视口析构后再调用 `shutdown()` | 视口析构时要释放自己的交换链 |
| 导入、布尔、特征等改变几何后调用 `syncDocumentGpuCache(doc)` | 刷新享元原型的 GPU 缓冲 |
| 只改可见性、颜色、显示设置时调用 `requestFrame()` | 触发重绘即可，无需重建缓冲 |
| 网格容器由宿主持有，生命周期长于视口 | 视口只保存指针 |
| 耗时操作放后台线程，完成后在主线程替换文档或网格 | 渲染与拾取都在主线程读取文档 |

`MxUi::runAsyncWithProgress` 可直接用于后台执行并显示可取消的进度窗，演示程序的导入与剖分都采用这一方式。

---

## 6. 接口速查

### 6.1 装配文档 `MxGeo::MxAssemblyDocument`

```cpp
doc.resetToEmptyAssembly("新建装配");
doc.importCadFile(path, err);                         // STEP / IGES / STL / OBJ / glTF / BREP
doc.exportStepFile(path, doc.rootNodeId(), err);

// 参数化基本体：Box(长宽高) Cylinder(半径,高) Sphere(半径) Cone(底半径,顶半径,高) Torus(主半径,管半径)
MxGeo::ParametricPrimitiveSpec spec{MxGeo::PrimitiveKind::Box, 60, 40, 30};
uint32_t nodeId = doc.createPrimitivePart(doc.rootNodeId(), "块", spec, QMatrix4x4(), Qt::gray, err);
doc.updatePrimitiveParameters(protoId, newSpec, err);  // 共享原型的实例同步更新

doc.applyBooleanOperation(MxGeo::BooleanOp::Cut, targetNode, toolNode, true, err);
doc.applyEdgeFillet(nodeId, {edge1, edge2}, 3.0, err);
doc.applyEdgeChamfer(nodeId, {edge1}, 1.5, err);
doc.applyFaceShellHollow(nodeId, {topFace}, 2.0, err);
doc.healAndSewShape(nodeId, 0.01, err);

// 装配树
doc.createSubAssembly(parentId, "子装配");
doc.reparentNode(nodeId, newParentId);
doc.setNodeWorldTransform(nodeId, matrix);
doc.removeNodesAndSubtrees({nodeId});
doc.isolateSubtree(nodeId);  doc.showAllNodes();

// 查询与分析
doc.nodes();  doc.node(id);  doc.prototype(protoId);
doc.computeSceneWorldBounds();
doc.computeSubtreeRigidMassProperties(nodeId);       // 体积、质量、质心、惯量
doc.measureMinimumDistance(hitA, hitB);              // 点线面零件任意组合的精确最小距离
doc.checkAssemblyInterferences();                    // 静态干涉
doc.raycastDepthLayers(rayOrigin, rayDir);           // CPU 多层穿透求交
```

文档支持拷贝，可在后台线程对副本做重计算，完成后整体替换。`captureSnapshot()` 与 `restoreSnapshot()` 适合实现撤销重做。

### 6.2 草图 `MxSketch::MxSketchDocument`

```cpp
MxSketch::MxSketchDocument sk("草图_1");
sk.setPlaneFromDatum(0);                              // 0=XY 1=XZ 2=YZ，或 setPlaneFromPickedFace(hit)
auto rect = sk.addRectangle2D(0, 0, 80, 50);
auto hole = sk.addCircle2D(40, 25, 10);
sk.solver().addRadius(hole, 10.0);                    // 尺寸与几何约束都在 solver() 上添加
auto diag = sk.solveAndDiagnose();                    // 自由度、冗余与冲突约束诊断

TopoDS_Shape solid = sk.extrudeToSolid(20.0, false, err);
doc.addCustomShapePart(doc.rootNodeId(), "拉伸体", solid, QMatrix4x4(), Qt::gray);
```

约束求解器 `MxGcs::MxGcsSolver` 提供重合、点在线上、中点、水平、竖直、平行、垂直、共线、相切、同心、相等、对称、固定、距离、半径直径、角度等约束。

### 6.3 网格 `MxMesh::MxMeshEngine`

```cpp
MxMesh::MeshSizingConfig cfg;
cfg.globalMaxSizeMm = 4.0;           // 或 cfg.autoScalePerPrototype = true
cfg.globalMinSizeMm = 0.8;
cfg.curvatureAngleDeg = 18.0;        // 曲率加密弦角
cfg.growthRate = 1.25;
cfg.elementOrder  = MxMesh::MeshElementOrder::QuadraticSecondOrder;  // Tet10 / Tri6
cfg.surfacePolicy = MxMesh::SurfaceMeshPolicy::QuadDominant;         // 四边形为主
cfg.generateVolumeTetMesh = true;
cfg.localFaceSizesMm[faceId] = 1.0;  // 局部面尺寸
cfg.refinementZones.push_back({center, 10.0f, 0.5});                 // 球形加密区

// 单个原型，线程安全，可并发调用
MxMesh::MxMeshEngine::generatePrototypeMesh(*doc.prototype(protoId), cfg, mesh, err, &cancelFlag);
// 整个装配，按享元原型去重后多线程并行
MxMesh::MxMeshEngine::generateAssemblyMeshesParallel(doc, cfg, protoMeshes, err, &cancelFlag);

MxMesh::MxMeshEngine::autoFixPoorElements(mesh, 0.28);
MxMesh::MxMeshEngine::createRbeSpiderOnFace(mesh, proto, faceId, false, "RBE2_1", err);
MxMesh::MxMeshEngine::exportPartMeshToInp(mesh, doc.effectiveWorldMatrix(nodeId), "Part", "part.inp", err);
QString s = mesh.report.summaryLine();   // 节点、单元数、水密性、翻转单元、质量统计
```

视口按“实例网格优先，其次原型网格”的顺序解析网格。只想给某一个实例单独剖分时，把结果放进 `instanceMeshes[nodeId]`；不希望某实例沿用原型网格时，把它加入 `protoMeshExcludedNodes`。

### 6.4 视口 `MxRender::MxBgfxViewport`

```cpp
auto& rs = view->renderSettings();
rs.displayMode = MxRender::DisplayMode::ShadedWithEdges;   // ShadedOnly / Wireframe / HiddenLineDash
rs.showFiniteElementMesh = true;
rs.femEdgeMode = MxRender::FemEdgeDisplayMode::ElementAndFeatureEdges;
rs.meshQualityColorMode = true;     // 单元质量云图
rs.meshShrinkEnabled = true;        // 单元内缩
rs.sectionEnabled = true;           // 剖切：法向指向被裁掉的一侧
rs.sectionNormal = {0, -1, 0};
rs.sectionOffset = 0.0f;
rs.explosionFactor = 0.5f;          // 装配爆炸
rs.showBrandLogo = false;           // 关闭右上角水印
rs.showCoordTriad = true;           // 左下角可点击坐标轴

view->camera().setOrthographic(true);
view->setStandardView(MxRender::StandardView::Isometric);
view->fitAll();
view->setNavigationPreset(MxRender::ViewportNavigationPreset::MxSimStyle);
view->setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter);
view->setPickFilterMode(MxRender::PickFilterMode::FaceOnly);

MxGeo::SmartPickHit hit = view->performSmartPickAt(pos);  // 含圆孔轴线、圆心等解析特征推理
QImage img = view->grabFramebufferImage();                  // 与屏幕一致的离屏截图
```

常用信号：`hoverHitChanged`、`selectionChanged`、`deleteSelectionRequested`、`cameraChanged`、`gizmoTransformCommitted`、`sketchModified`、`viewportContextMenuRequested`。

选择集、悬停、临时高亮、特征预览、草图预览、变换手柄、网格指针都放在共享的 `SceneSelectionState` 中，多个视口共享同一个对象即可保持同步。

---

## 7. 演示查看器

| 区域 | 功能 |
| --- | --- |
| 工具栏 | 新建、打开模型、示例装配、基本体、生成网格、清除网格、标准视图、导出 STEP、导出网格 |
| 左侧装配树 | 勾选控制显隐，点击节点高亮对应零件，第二列显示网格单元数 |
| 右侧面板 | 几何显示模式、正交投影、鼠标操作风格、拾取过滤、剖切；网格尺寸、阶次、表面网格类型、体网格、网格边、质量云图、单元内缩 |
| 底部日志 | 导入耗时、网格统计与质量摘要 |
| 状态栏 | 悬停对象、拓扑类型、坐标、解析特征中心、穿透层数 |

默认鼠标操作（迈曦风格，可在右侧面板切换到其他四种风格）：

| 操作 | 效果 |
| --- | --- |
| 左键拖动 | 旋转，默认绕模型中心 |
| 中键拖动 | 平移 |
| 滚轮 | 以光标为中心缩放 |
| Ctrl + 左键 | 单选拾取 |
| Shift + 左键拖动 | 框选 |
| 双击模型表面 | 设为旋转中心 |
| 点击左下角坐标轴 | 切换到对应标准视图 |
| Delete | 删除选中零件 |

---

## 8. 参考代码说明

`reference/workbench_ui` 是原平台中几何建模、草图、网格三个工作台的界面实现，包括特征参数面板、草图工具条、网格参数面板等。它们依赖完整主窗口和功能区框架，**不参与本包编译**，用于了解内核接口在真实界面中的组织方式，可按需摘取。

---

## 9. 已知限制

- 默认验证平台为 Windows x64 + Direct3D 11。源码保留了 Linux OpenGL 分支，本包未做验证。
- `MxPostOverlayTypes.h` 中保留了通用后处理叠加层类型（云图色标、矢量箭头、轨迹线、符号等）。它们只是绘制数据结构，不依赖任何求解器，不使用时保持为空即可。
- `MxParamWidgets` 是参数面板常用控件集合，演示程序未使用，供需要统一风格的面板开发时选用。
- 中文界面字体按“微软雅黑、黑体”的顺序自动选择，未随包附带字体文件。

---

## 10. 版本信息

| 项目 | 内容 |
| --- | --- |
| 来源 | MxSim 新一代桌面平台 `next-occ-bgfx` 分支 |
| 打包日期 | 2026-12-18 |
| 本包剔除 | 多体动力学与机电液、模态与应力恢复、曲线与报告、智能助手、许可证与加密、主窗口与工作台框架、行业插件 |
| 自检结果 | D3D11 渲染、22 零件示例装配、9 个原型 53489 个四面体零翻转、剖切与质量云图、拾取、STEP 回读全部通过 |
