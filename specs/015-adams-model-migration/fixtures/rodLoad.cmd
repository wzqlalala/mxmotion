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
floating_marker create floating_marker_name=.rod.ground.balance
force create direct general_force general_force_name=.rod.air i_marker_name=.rod.link.B j_floating_marker_name=.rod.ground.balance ref_marker_name=.rod.ground.ref x_force_function="4+100*TIME" y_force_function="-2" z_force_function="3" x_torque_function="3" y_torque_function="2" z_torque_function="0.5"
