defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
model create model_name=flexbar
defaults coordinate_system default_coordinate_system=.flexbar.ground
marker create marker_name=.flexbar.ground.pivot location=0,0,0
part create flexible_body name_and_position flexible_body_name=.flexbar.link modal_neutral_file_name="./coupler.mnf" damping_ratio="0.02" location=50.0029944772,-0.000117044494241,25.0018214431 orientation=0,0,0
part create flexible_body modal_ics flexible_body_name=.flexbar.link selected_modes=1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16
defaults coordinate_system default_coordinate_system=.flexbar.link
marker create marker_name=.flexbar.link.inner node_id=302 orientation=0d,0d,0d
marker create marker_name=.flexbar.link.outer node_id=303 orientation=0d,0d,0d
marker create marker_name=.flexbar.link.offset node_id=303 location=49.99700552,1.5001170444942,24.99817856 orientation=0d,0d,0d
marker create marker_name=.flexbar.link.opposite node_id=302 location=49.99700552,1.5001170444942,24.99817856 orientation=0d,0d,0d
marker create marker_name=.flexbar.link.tip node_id=303 location=59.99700552,1.5001170444942,24.99817856 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.flexbar.ground
constraint create joint fixed joint_name=.flexbar.support i_marker_name=.flexbar.link.inner j_marker_name=.flexbar.ground.pivot
force create body gravitational gravity_field_name=.flexbar.gravity x_component_gravity=0 y_component_gravity=-9806.65 z_component_gravity=0
simulation single_run transient type=dynamic end_time=0.001 number_of_steps=100
