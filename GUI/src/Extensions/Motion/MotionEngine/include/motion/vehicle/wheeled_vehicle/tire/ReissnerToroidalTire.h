#ifndef REISSNER_TOROIDAL_TIRE_H
#define REISSNER_TOROIDAL_TIRE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/tire/ReissnerTireBase.h"
#include "motion/fea/ElementShellReissner4.h"

namespace motion {
namespace vehicle {

class MOTION_VEHICLE_API ReissnerToroidalTire : public MotionReissnerTire {
  public:
    ReissnerToroidalTire(const std::string& name);
    ~ReissnerToroidalTire() {}

    virtual double GetRadius() const override { return m_rim_radius + m_height; }
    virtual double GetRimRadius() const override { return m_rim_radius; }
    virtual double GetWidth() const override { return 2 * m_height; }
    virtual double GetDefaultPressure() const override { return m_default_pressure; }
    virtual std::vector<std::shared_ptr<fea::MotionNodeFEAbase>> GetConnectedNodes() const override;

    void SetRimRadius(double rimRadius_) { m_rim_radius = rimRadius_; }
    void SetHeight(double height_) { m_height = height_; }
    void SetThickness(double thickness_) { m_thickness = thickness_; }

    void SetDivCircumference(int divcirc_) { m_div_circumference = divcirc_; }
    void SetDivWidth(int divwidth_) { m_div_width = divwidth_; }

    void SetContactMaterial(std::shared_ptr<MotionMaterialSurfaceSMC> mat) { m_mat = mat; }

    void SetPressure(double pressure_) { m_default_pressure = pressure_; }
    void SetAlpha(double alpha_) { m_alpha = alpha_; }
    virtual void CreateMesh(const MotionFrameMoving<>& wheel_frame, VehicleSide side) override;

  private:
    virtual void CreateContactMaterial() override;

    double m_rim_radius;
    double m_height;
    double m_thickness;

    int m_div_circumference;
    int m_div_width;

    double m_default_pressure;
    double m_alpha;

    std::shared_ptr<MotionMaterialSurfaceSMC> m_mat;
};

}  // end namespace vehicle
}  // end namespace motion

#endif
