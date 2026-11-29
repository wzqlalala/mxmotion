#ifndef MOTION_IRR_GUI_H
#define MOTION_IRR_GUI_H

#include <irrlicht.h>

#include "motion/irrlicht/ApiIrr.h"
#include "motion/irrlicht/IrrTools.h"

namespace motion {

// Forward references
class MotionSystem;

namespace irrlicht {

// Forward references
class MotionIrrEventReceiver;
class MotionVisualSystemIrrlicht;

/// Irrlicht GUI attached to a MotionVisualSystemIrrlicht.
class MotionApiIrr MotionIrrGUI {
  public:
    MotionIrrGUI();
    ~MotionIrrGUI();

    /// Perform operations after opening the Irrlicht scene for the current frame.
    void BeginScene();

    /// Render the GUI.
    void Render();

    /// Perform operations before closing the Irrlicht scene for the current frame.
    void EndScene();

  private:
    void Initialize(MotionVisualSystemIrrlicht* vis);

    void DrawCollisionShapes(irr::video::SColor color);

    void DumpSystemMatrices();

    irr::IrrlichtDevice* GetDevice() { return m_device; }
    irr::video::IVideoDriver* GetVideoDriver() { return m_device->getVideoDriver(); }
    irr::scene::ISceneManager* GetSceneManager() { return m_device->getSceneManager(); }
    irr::scene::ICameraSceneNode* GetActiveCamera() { return m_device->getSceneManager()->getActiveCamera(); }
    irr::gui::IGUIEnvironment* GetGUIEnvironment() { return m_device->getGUIEnvironment(); }

    /// Attach a custom event receiver to the application.
    void AddUserEventReceiver(irr::IEventReceiver* receiver);

    /// 设置 active tab on the info panel.
    void SetInfoTab(int ntab) { g_tabbed->setActiveTab(ntab); }

    /// 设置 amplitude of the shown mode (only if some MotionModalAssembly is found).
    void SetModalAmplitude(double val);

    /// 设置 speed of the shown mode (only if some MotionModalAssembly is found).
    void SetModalSpeed(double val);

    /// 设置 label mode for contacts
    void SetContactsLabelMode(ContactsLabelMode mm) { g_labelcontacts->setSelected((int)mm); }
    /// 设置 draw mode for contacts
    void SetContactsDrawMode(ContactsDrawMode mm) { g_drawcontacts->setSelected((int)mm); }
    /// 设置 label mode for links
    void SetLinksLabelMode(LinkLabelMode mm) { g_labellinks->setSelected((int)mm); }
    /// 设置 draw mode for links
    void SetLinksDrawMode(LinkDrawMode mm) { g_drawlinks->setSelected((int)mm); }
    /// Set if the AABB collision shapes will be plotted
    void SetPlotAABB(bool val) { g_plot_aabb->setChecked(val); }
    /// Set if the COG frames will be plotted
    void SetPlotCOGFrames(bool val) { g_plot_cogs->setChecked(val); }
    /// Set if the collision shapes will be plotted
    void SetPlotCollisionShapes(bool val) { g_plot_collisionshapes->setChecked(val); }
    /// Set if the link frames will be plotted
    void SetPlotLinkFrames(bool val) { g_plot_linkframes->setChecked(val); }
    /// Set if the COG frames will be plotted
    void SetPlotConvergence(bool val) { g_plot_convergence->setChecked(val); }

    /// 设置 scale for symbol drawing (link frames, COGs, etc.)
    void SetSymbolscale(double val);

    bool initialized;

    bool show_infos;
    bool show_profiler;
    bool show_explorer;

    double symbolscale;

    double camera_auto_rotate_speed;

    bool modal_show;
    int modal_mode_n;
    double modal_amplitude;
    double modal_speed;
    double modal_phi;
    double modal_current_mode_n;
    double modal_current_freq;
    double modal_current_dampingfactor;

    MotionVisualSystemIrrlicht* m_vis;
    MotionSystem* m_system;
    irr::IrrlichtDevice* m_device;

    MotionIrrEventReceiver* m_receiver;                      ///< default event receiver
    std::vector<irr::IEventReceiver*> m_user_receivers;  ///< optional user-defined receivers

    std::shared_ptr<collision::MotionCollisionSystem::VisualizationCallback> m_drawer;  ///< collision callback

    irr::gui::IGUITabControl* g_tabbed;

    irr::gui::IGUIStaticText* g_textFPS;
    irr::gui::IGUIComboBox* g_drawcontacts;
    irr::gui::IGUIComboBox* g_labelcontacts;
    irr::gui::IGUIComboBox* g_drawlinks;
    irr::gui::IGUIComboBox* g_labellinks;
    irr::gui::IGUICheckBox* g_plot_aabb;
    irr::gui::IGUICheckBox* g_plot_cogs;
    irr::gui::IGUICheckBox* g_plot_collisionshapes;
    irr::gui::IGUICheckBox* g_plot_linkframes;
    irr::gui::IGUICheckBox* g_plot_convergence;

    irr::gui::IGUIEditBox* g_symbolscale;
    irr::gui::IGUIStaticText* g_textHelp;

    irr::gui::IGUIScrollBar* g_modal_mode_n;
    irr::gui::IGUIStaticText* g_modal_mode_n_info;
    irr::gui::IGUIEditBox* g_modal_amplitude;
    irr::gui::IGUIEditBox* g_modal_speed;

    irr::gui::IGUITreeView* g_treeview;

    friend class MotionIrrEventReceiver;
    friend class MotionVisualSystemIrrlicht;
};

}  // namespace irrlicht
}  // namespace motion

#endif
