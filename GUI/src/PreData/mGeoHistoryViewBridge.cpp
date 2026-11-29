#include "mGeoHistoryViewBridge.h"

#include "mGeoEngineServices.h"        // mGeoEngineHandle 完整类型（setHistoryViewProvider）
#include "mViewportModel.h"            // getPreRenderWidget
#include "mViewportModelManager.h"     // 当前视口模型

#include "mxr/basic/Camera.h"          // CameraState
#include "mxr/view/CCSMRendWidget.h"   // 前处理渲染窗口（mBaseRend 派生）

namespace MechPreData
{
	namespace GeoHistoryViewBridge
	{
		namespace
		{
			// 当前视口模型的前处理渲染窗口；启动早期/headless 下可能为空。
			mxr::CCSMRendWidget* currentPreRend()
			{
				mViewportModel* model = mViewportModelManager::getInstance()->getCurrentViewportModel();
				return model ? model->getPreRenderWidget() : nullptr;
			}

			// 渲染层相机态 → 引擎中立视角快照（只搬权威字段：位姿与投影参数；
			// 矩阵/窗口字段是每帧派生值，不随步保存）。
			EventDispatcher::mGeoViewState toGeoView(const mxr::CameraState& cam)
			{
				EventDispatcher::mGeoViewState view;
				view.valid = true;
				view.eye = { cam.eye.x, cam.eye.y, cam.eye.z };
				view.center = { cam.center.x, cam.center.y, cam.center.z };
				view.up = { cam.up.x, cam.up.y, cam.up.z };
				view.panOffset = { cam.pan_offset.x, cam.pan_offset.y, cam.pan_offset.z };
				view.fov = cam.fov;
				view.orthoZoom = cam.ortho_zoom;
				view.orthoZoomDefault = cam.ortho_zoom_default;
				view.zNear = cam.z_near;
				view.zFar = cam.z_far;
				view.projectionType = cam.projection_type == mxr::CameraState::ProjectionType::PERSPECTIVE ? 0 : 1;
				view.controlType = cam.control_type == mxr::CameraState::ControlType::MoveCenter ? 0 : 1;
				return view;
			}
		}

		EventDispatcher::mGeoViewState captureCurrentView()
		{
			mxr::CCSMRendWidget* rend = currentPreRend();
			if (rend == nullptr)
			{
				return EventDispatcher::mGeoViewState{};
			}
			return toGeoView(rend->GetCurrentCameraState());
		}

		void applyRestoredView(const EventDispatcher::mGeoViewState& view)
		{
			mxr::CCSMRendWidget* rend = currentPreRend();
			if (!view.valid || rend == nullptr)
			{
				return;
			}

			// 以当前相机态为底本：窗口/设备像素字段属于渲染窗口（唯一写入者是
			// resize），历史视角只回放位姿与投影参数——与渲染层 recoverCameraState
			// 保留窗口尺寸的约定一致。矩阵由 updatePaint 的 paint 链内
			// applyStateToCamera 从这些字段重算并同步后端。
			mxr::CameraState cam = rend->GetCurrentCameraState();
			cam.eye = glm::dvec3(view.eye[0], view.eye[1], view.eye[2]);
			cam.center = glm::dvec3(view.center[0], view.center[1], view.center[2]);
			cam.up = glm::dvec3(view.up[0], view.up[1], view.up[2]);
			cam.pan_offset = glm::dvec3(view.panOffset[0], view.panOffset[1], view.panOffset[2]);
			cam.fov = view.fov;
			cam.ortho_zoom = view.orthoZoom;
			cam.ortho_zoom_default = view.orthoZoomDefault;
			cam.z_near = view.zNear;
			cam.z_far = view.zFar;
			cam.projection_type = view.projectionType == 0
				? mxr::CameraState::ProjectionType::PERSPECTIVE
				: mxr::CameraState::ProjectionType::ORTHOGRAPHIC;
			cam.control_type = view.controlType == 0
				? mxr::CameraState::ControlType::MoveCenter
				: mxr::CameraState::ControlType::NoMoveCenter;

			rend->SetCurrentCameraState(cam);
			// 与其它相机操作一致：广播同步信号 + 驱动一次绘制。
			emit rend->signal_CameraSync();
			rend->updatePaint();
		}

		void registerProviderForEngine(GeoServer::mGeoEngineHandle* engine)
		{
			if (engine == nullptr)
			{
				return;
			}
			engine->setHistoryViewProvider(&captureCurrentView);
		}
	}
}
