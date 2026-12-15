#ifndef MOTION_VISUAL_SYSTEM_IRRLICHT_H
#define MOTION_VISUAL_SYSTEM_IRRLICHT_H

#include <string>
#include <unordered_set>

#include <irrlicht.h>

#include "motion/assets/VisualSystem.h"
#include "motion/assets/BoxShape.h"
#include "motion/assets/CylinderShape.h"
#include "motion/assets/SphereShape.h"
#include "motion/assets/CapsuleShape.h"
#include "motion/assets/ObjFileShape.h"
#include "motion/assets/VisualShape.h"
#include "motion/assets/TriangleMeshShape.h"
#include "motion/assets/Glyphs.h"
#include "motion/assets/PathShape.h"
#include "motion/assets/LineShape.h"

#include "motion/irrlicht/ApiIrr.h"
#include "motion/irrlicht/IrrNodeModel.h"
#include "motion/irrlicht/IrrEffects.h"
#include "motion/irrlicht/IrrGUI.h"

namespace motion {
namespace irrlicht {

/// Irrlicht-based Motion run-time 可视化 system.
class MotionApiIrr MotionVisualSystemIrrlicht : virtual public MotionVisualSystem {
  public:
    MotionVisualSystemIrrlicht();
    virtual ~MotionVisualSystemIrrlicht();

    /// Attach another Motion system to the run-time 可视化 system.
    /// Currently only the first associated Motion system is rendered. 
    virtual void AttachSystem(MotionSystem* sys) override;

    /// Enable/disable antialias (default true).
    /// Must be called before Initialize().
    void SetAntialias(bool val);

    /// Enable/disable full-screen mode (default false).
    /// Must be called before Initialize().
    void SetFullscreen(bool val);

    /// Enable/disable shadows (default false).
    /// Must be called before Initialize().
    void SetShadows(bool val);

    /// 设置 device driver type (default irr::video::EDT_DIRECT3D9).
    /// Must be called before Initialize().
    void SetDriverType(irr::video::E_DRIVER_TYPE driver_type);

    /// 设置 window size (default 640x480).
    /// Must be called before Initialize().
    void SetWindowSize(unsigned int width, unsigned int height);

    /// 设置 windoiw title (default "").
    /// Must be called before Initialize().
    void SetWindowTitle(const std::string& win_title);

    /// Use Y-up camera rendering (default CameraVerticalDir::Y).
    /// Must be called before Initialize().
    void SetCameraVertical(CameraVerticalDir vert);

    /// 设置 Irrlicht logging level (default irr::ELL_INFORMATION).
    /// Must be called before Initialize().
    void SetLogLevel(irr::ELOG_LEVEL log_level);

    /// 设置 scale for symbol drawing (default: 1).
    void SetSymbolScale(double scale);

    /// Initialize the 可视化 system.
    /// This creates the Irrlicht device using the current values for the optional device parameters.
    virtual void Initialize();

    /// Add a logo in a 3D scene.
    /// Has no effect, unles called after Initialize().
    void AddLogo(const std::string& logo_filename = GetMotionDataFile("logo_motionengine_alpha.png"));

    /// Add a camera in an Irrlicht 3D scene.
    /// The camera rotation/pan is controlled by mouse left and right buttons, the zoom is controlled by mouse wheel or
    /// rmb+lmb+mouse, the position can be changed also with keyboard up/down/left/right arrows, the height can be
    /// changed with keyboard 'PgUp' and 'PgDn' keys. Optional parameters are position and target.
    /// Has no effect, unles called after Initialize().
    void AddCamera(const MotionVector<>& pos, MotionVector<> targ = VNULL);

    /// Add a sky box in a 3D scene.
    /// Note: it is assumed that the specified "texture_dir" directory contains the following three texture images:
    /// sky_lf.jpg, sky_up.jpg, sky_dn.jpg.
    /// Has no effect, unless called after Initialize().
    void AddSkyBox(const std::string& texture_dir = GetMotionDataFile("skybox/"));

    /// Add a directional light to the scene.
    /// Has no effect, unles called after Initialize().
    /// Light direction is defined by:
    /// - elevation (deg) between 0 (at the horizon) and 90 (above)
    /// - azimuth (deg) between 0 and 360, with 0 = South (-X), 90 = East (-Y), 180 = North (+X), 270 = West (+Y)
    irr::scene::ILightSceneNode* AddLightDirectional(double elevation = 60,                         ///< light elevation
                                                     double azimuth = 60,                            ///< light azimuth
                                                     MotionColor ambient = MotionColor(0.5f, 0.5f, 0.5f),   ///< ambient color
                                                     MotionColor specular = MotionColor(0.2f, 0.2f, 0.2f),  ///< specular color
                                                     MotionColor diffuse = MotionColor(1.0f, 1.0f, 1.0f)    ///< diffuse color
    );

    /// Add a point light to the scene.
    /// Has no effect, unles called after Initialize().
    irr::scene::ILightSceneNode* AddLight(const MotionVector<>& pos,
                                          double radius,
                                          MotionColor color = MotionColor(0.7f, 0.7f, 0.7f));

    /// Add a point light that cast shadow (using soft shadows/shadow maps)
    /// Note that the quality of the shadow strictly depends on how close 'near_value' and 'far_value' are to the
    /// bounding box of the scene. Use AddShadow() to enable shadows for an object or for the entire scene.
    /// Has no effect, unless called after Initialize().
    irr::scene::ILightSceneNode* AddLightWithShadow(const MotionVector<>& pos,
                                                    const MotionVector<>& aim,
                                                    double radius,
                                                    double near_value,
                                                    double far_value,
                                                    double angle,
                                                    unsigned int resolution = 512,
                                                    MotionColor color = MotionColor(1, 1, 1),
                                                    bool directional = false,
                                                    bool clipborder = true);

    /// Simple shortcut to set two point lights in the scene.
    /// For more precise control on lights, use AddLight() or just use Irrlicht directly.
    /// Has no effect, unless called after Initialize().
    void AddTypicalLights();

    /// Attach a custom event receiver to the application.
    void AddUserEventReceiver(irr::IEventReceiver* receiver);

    /// Enable shadow maps for all visual models in a scene or only for a single physics item.
    /// A shadow-enabled light must be added to the scene with
    /// Shadow maps in Irrlicht may slow 可视化 a bit. Also, one must remember to add shadow-enabled light, using
    /// AddLightWithShadow().
    /// Has no effect, unless called after Initialize().
    void EnableShadows(std::shared_ptr<MotionPhysicsItem> item = nullptr);

    /// Enable contact rendering (default: none).
    /// Has no effect, unless called after the visual system is initialized and attached.
    void EnableContactDrawing(ContactsDrawMode mode);

    /// Enable rendering of link (joint) frames (default: none).
    /// Has no effect, unless called after the visual system is initialized and attached.
    void EnableLinkDrawing(LinkDrawMode mode);

    /// Enable rendering of body frames (default: false).
    /// Has no effect, unless called after the visual system is initialized and attached.
    void EnableBodyFrameDrawing(bool val);

    /// Enable rendering of link frames (default: false).
    /// Has no effect, unless called after the visual system is initialized and attached.
    void EnableLinkFrameDrawing(bool val);

    /// Enable rendering of collision shapes (default: false).
    /// Has no effect, unless called after the visual system is initialized and attached.
    void EnableCollisionShapeDrawing(bool val);

    /// Enable modal analysis 可视化 (default: false).
    /// If true, visualize an oscillatory motion of the n-th mode (only if some MotionModalAssembly is found).
    /// Otherwise, visualize the dynamic evolution of the associated system.
    virtual void EnableModalAnalysis(bool val) override;

    /// 设置 mode to be shown (only if some MotionModalAssembly is found).
    virtual void SetModalModeNumber(int val) override;

    /// 设置 amplitude of the shown mode (only if some MotionModalAssembly is found).
    virtual void SetModalAmplitude(double val) override;

    /// 设置 speed of the shown mode (only if some MotionModalAssembly is found).
    virtual void SetModalSpeed(double val) override;

    /// Show the realtime profiler in the 3D view.
    void ShowProfiler(bool val);

    /// Show the object explorer.
    void ShowExplorer(bool val);

    /// Show the info panel in the 3D view.
    void ShowInfoPanel(bool val);

    /// 设置 active tab on the info panel.
    /// Has no effect, unless called after the visual system is initialized and attached.
    void SetInfoTab(int ntab);

    irr::IrrlichtDevice* GetDevice() { return m_device; }
    irr::video::IVideoDriver* GetVideoDriver() { return m_device->getVideoDriver(); }
    irr::scene::ISceneManager* GetSceneManager() { return m_device->getSceneManager(); }
    irr::scene::ICameraSceneNode* GetActiveCamera() { return m_device->getSceneManager()->getActiveCamera(); }
    irr::gui::IGUIEnvironment* GetGUIEnvironment() { return m_device->getGUIEnvironment(); }

    /// Process all visual assets in the associated MotionSystem.
    /// This function is called by default by Initialize(), but can also be called later if further modifications to
    /// 可视化 assets occur.
    virtual void BindAll() override;

    /// Process the visual assets for the spcified physics item.
    /// This function must be called if a new physics item is added to the system or if changes to its visual model
    /// occur after the call to Initialize().
    virtual void BindItem(std::shared_ptr<MotionPhysicsItem> item) override;

    /// Run the Irrlicht device.
    /// Returns `false` if the device wants to be deleted.
    bool Run();

    /// Clean the canvas at the beginning of each animation frame.
    virtual void BeginScene(bool backBuffer = true, bool zBuffer = true, MotionColor color = MotionColor(0, 0, 0));

    /// Draw all 3D shapes and GUI elements at the current frame.
    /// This function is typically called inside a loop such as
    /// <pre>
    ///    while(vis->Run()) {...}
    /// </pre>
    virtual void Render();

    /// End the scene draw at the end of each animation frame.
    virtual void EndScene();

    /// 返回一个 fixed-size font for rendering GUI.
    irr::gui::IGUIFont* GetMonospaceFont() const { return m_monospace_font; }

    /// Create a snapshot of the last rendered frame and save it to the provided file.
    /// The file extension determines the image format.
    virtual void WriteImageToFile(const std::string& filename) override;

  private:
    /// Create the MotionIrrNodes for all visual model instances in the specified assembly.
    void CreateIrrNodes(const MotionAssembly* assembly, std::unordered_set<const MotionAssembly*>& trace);

    /// Create the MotionIrrNodeModel for the visual model instance of the specified physics item.
    void CreateIrrNode(std::shared_ptr<MotionPhysicsItem> item);

    /// Populate the MotionIrrNodeModel for the visual model instance of the specified physics item.
    void PopulateIrrNode(irr::scene::ISceneNode* node,
                         std::shared_ptr<MotionVisualModel> model,
                         const MotionFrame<>& parent_frame);

    /// Purge Irrlicht nodes associated with a deleted physics item or with a deleted visual model.
    void PurgeIrrNodes();

    /// Add shadow to an Irrlicht node.
    void AddShadowToIrrNode(irr::scene::ISceneNode* node);

    /// Perform necessary setup operations at the beginning of a time step.
    virtual void OnSetup(MotionSystem* sys) override;

    /// Perform necessary update operations at the end of a time step.
    virtual void OnUpdate(MotionSystem* sys) override;

    /// Remove all 可视化 objects from this 可视化 system.
    virtual void OnClear(MotionSystem* sys) override;

    std::unordered_map<MotionPhysicsItem*, std::shared_ptr<MotionIrrNodeModel>> m_nodes;

    bool m_yup;                                        ///< use Y-up if true, Z-up if false
    std::string m_win_title;                           ///< window title
    irr::SIrrlichtCreationParameters m_device_params;  ///< Irrlicht device parameters
    irr::IrrlichtDevice* m_device;                     ///< Irrlicht 可视化 device
    irr::gui::IGUIFont* m_monospace_font;              ///< Fixed-size font
    irr::scene::ISceneNode* m_container;               ///< Irrlicht scene container
    std::unique_ptr<MotionIrrGUI> m_gui;                   ///< associated Irrlicht GUI and event receiver
    std::unique_ptr<EffectHandler> m_effect_handler;   ///< effect handler for shadow maps
    bool m_use_effects;                                ///< flag to enable/disable effects
    bool m_modal;                                      ///< visualize modal analysis

    // shared meshes
    irr::scene::IAnimatedMesh* sphereMesh;
    irr::scene::IMesh* cubeMesh;
    irr::scene::IMesh* cylinderMesh;
    irr::scene::IMesh* capsuleMesh;
};

}  // namespace irrlicht
}  // namespace motion

#endif
