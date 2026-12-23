defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
model create model_name=tandem
defaults coordinate_system default_coordinate_system=.tandem.ground
marker create marker_name=.tandem.ground.origin location=0,0,0 orientation=0d,0d,0d
part create rigid_body name_and_position part_name=.tandem.lower location=0,0,120 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.tandem.lower
marker create marker_name=.tandem.lower.cm location=0,0,0 orientation=0d,0d,0d
part create rigid_body mass_properties part_name=.tandem.lower center_of_mass_marker=.tandem.lower.cm mass=1.8 ixx=400 iyy=400 izz=500
geometry create shape ellipsoid ellipsoid_name=.tandem.lower.bob center_marker=.tandem.lower.cm xscale=32 yscale=32 zscale=13
constraint create joint translational joint_name=.tandem.guide1 i_marker_name=.tandem.lower.cm j_marker_name=.tandem.ground.origin
defaults coordinate_system default_coordinate_system=.tandem.ground
part create rigid_body name_and_position part_name=.tandem.upper location=0,0,205 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.tandem.upper
marker create marker_name=.tandem.upper.cm location=0,0,0 orientation=0d,0d,0d
part create rigid_body mass_properties part_name=.tandem.upper center_of_mass_marker=.tandem.upper.cm mass=1.2 ixx=240 iyy=240 izz=300
geometry create shape ellipsoid ellipsoid_name=.tandem.upper.bob center_marker=.tandem.upper.cm xscale=24 yscale=24 zscale=14
constraint create joint translational joint_name=.tandem.guide2 i_marker_name=.tandem.upper.cm j_marker_name=.tandem.ground.origin
part create equation differential_equation differential_equation_name=.tandem.u function="" implicit=off initial_condition=121
part create equation differential_equation differential_equation_name=.tandem.w function="" implicit=off initial_condition=83
force create direct single_component_force single_component_force_name=.tandem.support type_of_freedom=translational i_marker_name=.tandem.lower.cm j_marker_name=.tandem.ground.origin action_only=off function="-8*(DIF(.tandem.u)-120)-.03*VZ(.tandem.lower.cm,.tandem.ground.origin,.tandem.ground.origin)"
force create direct single_component_force single_component_force_name=.tandem.link type_of_freedom=translational i_marker_name=.tandem.upper.cm j_marker_name=.tandem.lower.cm action_only=off function="-6*(DIF(.tandem.w)-85)-.025*VZ(.tandem.upper.cm,.tandem.lower.cm,.tandem.lower.cm)"
part modify equation differential_equation differential_equation_name=.tandem.u function="VZ(.tandem.lower.cm,.tandem.ground.origin,.tandem.ground.origin)"
part modify equation differential_equation differential_equation_name=.tandem.w function="VZ(.tandem.upper.cm,.tandem.lower.cm,.tandem.lower.cm)"
force create body gravitational gravity_field_name=.tandem.gravity x_component_gravity=0 y_component_gravity=0 z_component_gravity=-9810
