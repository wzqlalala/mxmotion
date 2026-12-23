! Crank-rocker. Model dimensions in mm. The crank starts on the positive X axis.
defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
model create model_name=linkage
defaults coordinate_system default_coordinate_system=.linkage.ground
variable create variable_name=.linkage.crank_length real_value=48 units=length range=32,60 use_range=yes
variable create variable_name=.linkage.rpm real_value=60 range=15,120 use_range=yes
variable create variable_name=.linkage.period real_value=(60.0/.linkage.rpm)
variable create variable_name=.linkage.reach real_value=(230.0-.linkage.crank_length)
marker create marker_name=.linkage.ground.O location=0,0,0
marker create marker_name=.linkage.ground.D location=230,0,0
marker create marker_name=.linkage.ground.left location=0,0,-11
marker create marker_name=.linkage.ground.right location=230,0,-11
geometry create shape link link_name=.linkage.ground.frame i_marker=.linkage.ground.left j_marker=.linkage.ground.right width=35 depth=10
geometry create shape cylinder cylinder_name=.linkage.ground.pin_O center_marker=.linkage.ground.left length=21 radius=6
geometry create shape cylinder cylinder_name=.linkage.ground.pin_D center_marker=.linkage.ground.right length=21 radius=6
!
part create rigid_body name_and_position part_name=.linkage.crank location=0,0,0
defaults coordinate_system default_coordinate_system=.linkage.crank
marker create marker_name=.linkage.crank.O location=0,0,0
marker create marker_name=.linkage.crank.A location=(.linkage.crank_length),0,0
marker create marker_name=.linkage.crank.mid_eye location=(.linkage.crank_length/2),0,0
geometry create shape link link_name=.linkage.crank.arm i_marker=.linkage.crank.O j_marker=.linkage.crank.A width=24 depth=8
part create rigid_body mass_properties part_name=.linkage.crank density=7.801E-6
!
defaults coordinate_system default_coordinate_system=.linkage.ground
part create rigid_body name_and_position part_name=.linkage.rod location=(.linkage.crank_length),0,0
defaults coordinate_system default_coordinate_system=.linkage.rod
marker create marker_name=.linkage.rod.A location=0,0,0
marker create marker_name=.linkage.rod.B location=(.linkage.reach),125,0
marker create marker_name=.linkage.rod.eye_A location=0,0,10
marker create marker_name=.linkage.rod.eye_B location=(.linkage.reach),125,10
geometry create shape link link_name=.linkage.rod.arm i_marker=.linkage.rod.eye_A j_marker=.linkage.rod.eye_B width=19 depth=9
part create rigid_body mass_properties part_name=.linkage.rod density=7.801E-6
!
defaults coordinate_system default_coordinate_system=.linkage.ground
part create rigid_body name_and_position part_name=.linkage.rocker location=230,0,0
defaults coordinate_system default_coordinate_system=.linkage.rocker
marker create marker_name=.linkage.rocker.D location=0,0,0
marker create marker_name=.linkage.rocker.B location=0,125,0
geometry create shape link link_name=.linkage.rocker.arm i_marker=.linkage.rocker.D j_marker=.linkage.rocker.B width=24 depth=8
part create rigid_body mass_properties part_name=.linkage.rocker density=7.801E-6
!
defaults coordinate_system default_coordinate_system=.linkage.ground
constraint create joint revolute joint_name=.linkage.input i_marker_name=.linkage.crank.O j_marker_name=.linkage.ground.O
constraint create joint revolute joint_name=.linkage.wrist i_marker_name=.linkage.rod.A j_marker_name=.linkage.crank.A
constraint create joint revolute joint_name=.linkage.knuckle i_marker_name=.linkage.rod.B j_marker_name=.linkage.rocker.B
constraint create joint revolute joint_name=.linkage.output i_marker_name=.linkage.rocker.D j_marker_name=.linkage.ground.D
constraint create motion_generator motion_name=.linkage.motor joint_name=.linkage.input type_of_freedom=rotational function="360d*time/(.linkage.period)"
force create body gravitational gravity_field_name=.linkage.gravity x_component_gravity=0 y_component_gravity=-9810 z_component_gravity=0
output_control create request request_name=.linkage.orbit adams_id=1 output_type=displacement i_marker_name=.linkage.crank.mid_eye j_marker_name=.linkage.ground.O
output_control create request request_name=.linkage.path_B adams_id=2 output_type=displacement i_marker_name=.linkage.rod.B j_marker_name=.linkage.ground.O
output_control create request request_name=.linkage.bearing adams_id=3 f2="JOINT(.linkage.input,0,2,0)" f3="JOINT(.linkage.input,0,3,0)" f4="JOINT(.linkage.input,0,4,0)" f6="JOINT(.linkage.input,0,6,0)" f7="JOINT(.linkage.input,0,7,0)" f8="JOINT(.linkage.input,0,8,0)"
output_control create request request_name=.linkage.torque adams_id=4 f2="MOTION(.linkage.motor,0,8,0)"
simulation single_run transient model_name=.linkage initial_static=no end_time=(.linkage.period) number_of_steps=1000
