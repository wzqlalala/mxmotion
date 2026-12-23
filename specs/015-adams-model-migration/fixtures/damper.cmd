defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
model create model_name=carriage
defaults coordinate_system default_coordinate_system=.carriage.ground
marker create marker_name=.carriage.ground.origin location=0,0,0 orientation=0d,0d,0d
part create rigid_body name_and_position part_name=.carriage.slide location=0,0,80 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.carriage.slide
marker create marker_name=.carriage.slide.cm location=0,0,0 orientation=0d,0d,0d
part create rigid_body mass_properties part_name=.carriage.slide center_of_mass_marker=.carriage.slide.cm mass=2 ixx=400 iyy=400 izz=400
geometry create shape ellipsoid ellipsoid_name=.carriage.slide.bob center_marker=.carriage.slide.cm xscale=12 yscale=12 zscale=12
constraint create joint translational joint_name=.carriage.guide i_marker_name=.carriage.slide.cm j_marker_name=.carriage.ground.origin
defaults coordinate_system default_coordinate_system=.carriage.ground
data_element create spline spline_name=.carriage.rebound &
   x=-150,-100,-50,-10,0,10,50,100,150 &
   y=6,3,1,0.1,0,-0.15,-1.4,-2.8,-5.6 &
   linear_extrapolate=yes
force create direct force_vector force_vector_name=.carriage.excitation i_marker_name=.carriage.slide.cm j_part_name=.carriage.ground ref_marker_name=.carriage.ground.origin x_force_function="0" y_force_function="0" z_force_function="4*COS(45*TIME)"
force create direct single_component_force single_component_force_name=.carriage.Damper type_of_freedom=translational i_marker_name=.carriage.slide.cm j_marker_name=.carriage.ground.origin action_only=off &
   function="AKISPL(VR(.carriage.slide.cm,", &
            ".carriage.ground.origin),0,", &
            ".carriage.rebound,0)"
force create body gravitational gravity_field_name=.carriage.gravity x_component_gravity=0 y_component_gravity=0 z_component_gravity=0
