#ifndef MOTION_VISUALMATERIAL_H
#define MOTION_VISUALMATERIAL_H

#include <string>

#include "motion/core/Vector.h"
#include "motion/assets/Texture.h"
#include "motion/assets/Color.h"

namespace motion {

/// Definition of a visual material.
class MotionApi MotionVisualMaterial {
  public:
    MotionVisualMaterial();

    // Setting functions
    void SetAmbientColor(const MotionColor& rgb);
    void SetDiffuseColor(const MotionColor& rgb);
    void SetSpecularColor(const MotionColor& rgb);
    void SetEmissiveColor(const MotionColor& rgb);

    void SetSpecularExponent(float exponent);
    void SetOpacity(float o);
    void SetIllumination(int i);

    void SetKdTexture(const std::string& filename, float scale_x = 1, float scale_y = 1);
    void SetKsTexture(const std::string& filename, float scale_x = 1, float scale_y = 1);
    void SetNormalMapTexture(const std::string& filename, float scale_x = 1, float scale_y = 1);
    void SetMetallicTexture(const std::string& filename, float scale_x = 1, float scale_y = 1);
    void SetRoughnessTexture(const std::string& filename, float scale_x = 1, float scale_y = 1);
    void SetOpacityTexture(const std::string& filename, float scale_x = 1, float scale_y = 1);
    void SetWeightTexture(std::string filename) { weight_texture = filename; };

    void SetFresnelExp(float exp);
    void SetFresnelMax(float max);
    void SetFresnelMin(float min);
    void SetRoughness(float r);
    void SetMetallic(float m);
    void SetUseSpecularWorkflow(bool s) { use_specular_workflow = s; }

    void SetClassID(unsigned short int id) { class_id = id; }
    void SetInstanceID(unsigned short int id) { instance_id = id; }

    // accessor functions
    const MotionColor& GetAmbientColor() const { return Ka; }
    const MotionColor& GetDiffuseColor() const { return Kd; }
    const MotionColor& GetSpecularColor() const { return Ks; }
    const MotionColor& GetEmissiveColor() const { return Ke; }
    float GetSpecularExponent() const { return Ns; }
    float GetOpacity() const { return d; }
    int GetIllumination() const { return illum; }

    const std::string& GetKdTexture() const { return kd_texture.GetFilename(); }
    const std::string& GetKsTexture() const { return ks_texture.GetFilename(); }
    const std::string& GetNormalMapTexture() const { return normal_texture.GetFilename(); }
    const std::string& GetMetallicTexture() const { return metallic_texture.GetFilename(); }
    const std::string& GetRoughnessTexture() const { return roughness_texture.GetFilename(); }
    const std::string& GetOpacityTexture() const { return opacity_texture.GetFilename(); }
    const std::string& GetWeightTexture() { return weight_texture.GetFilename(); };

    const MotionVector2<float>& GetKdTextureScale() const { return kd_texture.GetScale(); }
    const MotionVector2<float>& GetKsTextureScale() const { return ks_texture.GetScale(); }
    const MotionVector2<float>& GetNormalMapTextureScale() const { return normal_texture.GetScale(); }
    const MotionVector2<float>& GetMetallicTextureScale() const { return metallic_texture.GetScale(); }
    const MotionVector2<float>& GetRoughnessTextureScale() const { return roughness_texture.GetScale(); }
    const MotionVector2<float>& GetOpacityTextureScale() const { return opacity_texture.GetScale(); }

    float GetFresnelExp() const { return fresnel_exp; }
    float GetFresnelMax() const { return fresnel_max; }
    float GetFresnelMin() const { return fresnel_min; }
    float GetRoughness() const { return roughness; }
    float GetMetallic() const { return metallic; }
    bool GetUseSpecularWorkflow() const { return use_specular_workflow; }
    unsigned short int GetClassID() const { return class_id; }
    unsigned short int GetInstanceID() const { return instance_id; }

    static std::shared_ptr<MotionVisualMaterial> Default();

  private:
    MotionColor Ka;  ///< ambient color
    MotionColor Kd;  ///< diffuse color
    MotionColor Ks;  ///< specular color
    MotionColor Ke;  ///< emissive color

    float fresnel_max;
    float fresnel_min;
    float fresnel_exp;
    float Ns;  ///< specular exponent
    float d;   ///< opacity

    int illum;  ///< illumination model (see http://www.fileformat.info/format/material/)

    float roughness;
    float metallic;

    bool use_specular_workflow;

    MotionTexture kd_texture;         ///< diffuse texture map
    MotionTexture ks_texture;         ///< specular texture map
    MotionTexture normal_texture;     ///< normal texture map
    MotionTexture metallic_texture;   ///< metallic texture map
    MotionTexture roughness_texture;  ///< roughness texture map
    MotionTexture opacity_texture;    ///< opacity texture map
    MotionTexture weight_texture;     ///< weight texture map

    unsigned short int class_id;
    unsigned short int instance_id;
};

}  // end namespace motion

#endif
