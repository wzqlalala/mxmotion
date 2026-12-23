defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
plugin load plugin_name=.MDI.plugins.amachinery
model create model_name=hoist
defaults coordinate_system default_coordinate_system=.hoist.ground
marker create marker_name=.hoist.ground.terminal location=-25,180,0 orientation=0d,0d,0d
marker create marker_name=.hoist.ground.end_mount location=25,180,0 orientation=0d,0d,0d
part create rigid_body name_and_position part_name=.hoist.carriage location=0,0,0 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.hoist.carriage
marker create marker_name=.hoist.carriage.cm location=0,0,0 orientation=0d,0d,0d
part create rigid_body mass_properties part_name=.hoist.carriage center_of_mass_marker=.hoist.carriage.cm mass=20 ixx=1000 iyy=1000 izz=1000
defaults coordinate_system default_coordinate_system=.hoist.ground
marker create marker_name=.hoist.ground.beam_ref location=-57,196,-14 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.ground.beam corner_marker=.hoist.ground.beam_ref diag_corner_coords=114,7,28
marker create marker_name=.hoist.ground.web_ref location=-57,203,-2 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.ground.web corner_marker=.hoist.ground.web_ref diag_corner_coords=114,18,4
marker create marker_name=.hoist.ground.cap_ref location=-57,221,-14 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.ground.cap corner_marker=.hoist.ground.cap_ref diag_corner_coords=114,5,28
marker create marker_name=.hoist.ground.leftBack_ref location=-33,174,-12 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.ground.leftBack corner_marker=.hoist.ground.leftBack_ref diag_corner_coords=16,22,5
marker create marker_name=.hoist.ground.leftFront_ref location=-33,174,7 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.ground.leftFront corner_marker=.hoist.ground.leftFront_ref diag_corner_coords=16,22,5
marker create marker_name=.hoist.ground.leftPin_ref location=-25,180,-14 orientation=0d,0d,0d
geometry create shape cylinder cylinder_name=.hoist.ground.leftPin center_marker=.hoist.ground.leftPin_ref radius=4.5 length=28
marker create marker_name=.hoist.ground.leftCap_ref location=-25,180,-16 orientation=0d,0d,0d
geometry create shape cylinder cylinder_name=.hoist.ground.leftCap center_marker=.hoist.ground.leftCap_ref radius=6 length=2
marker create marker_name=.hoist.ground.rightBack_ref location=17,174,-12 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.ground.rightBack corner_marker=.hoist.ground.rightBack_ref diag_corner_coords=16,22,5
marker create marker_name=.hoist.ground.rightFront_ref location=17,174,7 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.ground.rightFront corner_marker=.hoist.ground.rightFront_ref diag_corner_coords=16,22,5
marker create marker_name=.hoist.ground.rightPin_ref location=25,180,-14 orientation=0d,0d,0d
geometry create shape cylinder cylinder_name=.hoist.ground.rightPin center_marker=.hoist.ground.rightPin_ref radius=4.5 length=28
marker create marker_name=.hoist.ground.rightCap_ref location=25,180,-16 orientation=0d,0d,0d
geometry create shape cylinder cylinder_name=.hoist.ground.rightCap center_marker=.hoist.ground.rightCap_ref radius=6 length=2
defaults coordinate_system default_coordinate_system=.hoist.carriage
marker create marker_name=.hoist.carriage.bearing_ref location=0,0,-7 orientation=0d,0d,0d
geometry create shape cylinder cylinder_name=.hoist.carriage.bearing center_marker=.hoist.carriage.bearing_ref radius=11 length=14
marker create marker_name=.hoist.carriage.backCheek_ref location=-8,-42,-13 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.carriage.backCheek corner_marker=.hoist.carriage.backCheek_ref diag_corner_coords=16,42,5
marker create marker_name=.hoist.carriage.backEye_ref location=0,0,-13 orientation=0d,0d,0d
geometry create shape cylinder cylinder_name=.hoist.carriage.backEye center_marker=.hoist.carriage.backEye_ref radius=8 length=5
marker create marker_name=.hoist.carriage.frontCheek_ref location=-8,-42,8 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.carriage.frontCheek corner_marker=.hoist.carriage.frontCheek_ref diag_corner_coords=16,42,5
marker create marker_name=.hoist.carriage.frontEye_ref location=0,0,8 orientation=0d,0d,0d
geometry create shape cylinder cylinder_name=.hoist.carriage.frontEye center_marker=.hoist.carriage.frontEye_ref radius=8 length=5
marker create marker_name=.hoist.carriage.axle_ref location=0,0,-16 orientation=0d,0d,0d
geometry create shape cylinder cylinder_name=.hoist.carriage.axle center_marker=.hoist.carriage.axle_ref radius=4 length=32
marker create marker_name=.hoist.carriage.hub_ref location=0,0,-18 orientation=0d,0d,0d
geometry create shape cylinder cylinder_name=.hoist.carriage.hub center_marker=.hoist.carriage.hub_ref radius=5 length=2
marker create marker_name=.hoist.carriage.bridge_ref location=-10,-46,-13 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.carriage.bridge corner_marker=.hoist.carriage.bridge_ref diag_corner_coords=20,4,26
marker create marker_name=.hoist.carriage.loadTop_ref location=-14,-53,-12 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.carriage.loadTop corner_marker=.hoist.carriage.loadTop_ref diag_corner_coords=28,7,24
marker create marker_name=.hoist.carriage.load_ref location=-19,-78,-16 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.carriage.load corner_marker=.hoist.carriage.load_ref diag_corner_coords=38,25,32
marker create marker_name=.hoist.carriage.collar76_ref location=-20,-76,-17 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.carriage.collar76 corner_marker=.hoist.carriage.collar76_ref diag_corner_coords=40,3,34
marker create marker_name=.hoist.carriage.collar59_ref location=-20,-59,-17 orientation=0d,0d,0d
geometry create shape block block_name=.hoist.carriage.collar59 corner_marker=.hoist.carriage.collar59_ref diag_corner_coords=40,3,34
data_element create variable variable_name=.hoist.winch function="STEP(TIME,0,0,0.05,2)-STEP(TIME,0.05,0,0.1,2)"
data_element create variable variable_name=.hoist.return_winch function="-STEP(TIME,0,0,0.05,2)+STEP(TIME,0.05,0,0.1,2)"
amachinery cab cre ins=hoistLine use=create
amachinery cab pulley_p cre ins=groove use=create
amachinery cab anc cre ins=fixed use=create
amachinery cab pulley cre ins=idler use=create
amachinery cab anc cre ins=load use=create
amachinery cab cab cre ins=line use=create
amachinery cab pulley_p par ins=groove sys=hoistLine wid=14 dep=2 rad=1 ang=30 hertz_K=10000 hertz_E=1 hertz_Cm=0.1 friction_Mu=0 friction_Vt=20
amachinery cab anc par ins=fixed sys=hoistLine ref=ground.terminal len=winch
amachinery cab pulley par ins=idler sys=hoistLine ref=carriage.cm con=rev dia=50 pro=groove ine=geo den=7.8e-6 axi_rot=0,0,0 fli=off
amachinery cab anc par ins=load sys=hoistLine ref=ground.end_mount len=return_winch
amachinery cab cab par ins=line sys=hoistLine beg=fixed tra=idler end=load dia=2 den=7.8E-6 you=200000 rkx=1 rkb=1e-4 rkt=1e-3 dam=1e-8 vel=0 pre=100 sol=aut for=sim gra=off ine=off dis=off mes=0.15 zon=all del=800 pul=0,1,2,3,4,5,6 spa=0,1,2,3,4,5,6

simulation single_run transient model_name=.hoist initial_static=no end_time=0.1 number_of_steps=40000
