defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
model create model_name=rod
defaults coordinate_system default_coordinate_system=.rod.ground
marker create marker_name=.rod.ground.ref location=0,0,0 orientation=0d,0d,0d
part create rigid_body name_and_position part_name=.rod.link location=0,0,0 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.rod.link
marker create marker_name=.rod.link.P location=0,0,0 orientation=0d,0d,0d
marker create marker_name=.rod.link.cm location=100,0,0 orientation=0d,0d,0d
part create rigid_body mass_properties part_name=.rod.link center_of_mass_marker=.rod.link.cm mass=2 ixx=400 iyy=12000 izz=12000
marker create marker_name=.rod.link.B location=200,0,0 orientation=0d,0d,0d
geometry create shape link link_name=.rod.link.arm i_marker=.rod.link.P j_marker=.rod.link.B width=20 depth=10
constraint create joint revolute joint_name=.rod.hinge i_marker_name=.rod.link.P j_marker_name=.rod.ground.ref
force create body gravitational gravity_field_name=.rod.gravity x_component_gravity=0 y_component_gravity=-9810 z_component_gravity=0
