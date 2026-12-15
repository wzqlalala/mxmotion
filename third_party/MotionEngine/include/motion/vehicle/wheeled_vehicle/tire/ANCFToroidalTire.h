#ifndef ANCF_TOROIDAL_TIRE_H
#define ANCF_TOROIDAL_TIRE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/tire/ANCFTireBase.h"
#include "motion/fea/ElementShellANCF_3423.h"

namespace motion {
namespace vehicle {

class MOTION_VEHICLE_API ANCFToroidalTire : public MotionANCFTire {
  public:
    ANCFToroidalTire(const std::string& name);
    ~ANCFToroidalTire() {}

    virtual double GetRadius() const override { return m_rim_radius + m_height; }
    virtual double GetRimRadius() const override { return m_rim_radius; }
    virtual double GetWidth() const override { return 2 * m_height; }
    virtual double GetDefaultPressure() const override { return m_default_pressure; }
    virtual std::vector<std::shared_ptr<fea::MotionNodeFEAbase>> GetConnectedNodes() const override;

    void SetRimRadius(double rim_radius) { m_rim_radius = rim_radius; }
    void SetHeight(double height) { m_height = height; }
    void SetThickness(double thickness) { m_thickness = thickness; }

    void SetDivCircumference(int div_circumference) { m_div_circumference = div_circumference; }
    void SetDivWidth(int div_width) { m_div_width = div_width; }

    void SetContactMaterial(std::shared_ptr<MotionMaterialSurfaceSMC> mat) { m_mat = mat; }

    void SetPressure(double pressure) { m_default_pressure = pressure; }
    void SetAlpha(double alpha) { m_alpha = alpha; }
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
