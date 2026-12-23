defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
plugin load plugin_name=.MDI.plugins.amachinery
model create model_name=hoist
defaults coordinate_system default_coordinate_system=.hoist.ground
marker create marker_name=.hoist.ground.terminal location=-24,180,0 orientation=0d,0d,0d
marker create marker_name=.hoist.ground.end_mount location=24,180,0 orientation=0d,0d,0d
marker create marker_name=.hoist.ground.rail location=0,0,0 orientation=180d,90d,0d
part create rigid_body name_and_position part_name=.hoist.carriage location=0,0,0 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.hoist.carriage
marker create marker_name=.hoist.carriage.cm location=0,0,0 orientation=0d,0d,0d
part create rigid_body mass_properties part_name=.hoist.carriage center_of_mass_marker=.hoist.carriage.cm mass=200 ixx=1000 iyy=1000 izz=1000
marker create marker_name=.hoist.carriage.pin location=0,0,0 orientation=180d,90d,0d
constraint create joint translational joint_name=.hoist.slide i_marker_name=.hoist.carriage.pin j_marker_name=.hoist.ground.rail
force create body gravitational gravity_field_name=.hoist.gravity x_component_gravity=0 y_component_gravity=-9806.65 z_component_gravity=0
amachinery cab cre ins=hoistLine use=create
amachinery cab pulley_p cre ins=groove use=create
amachinery cab anc cre ins=fixed use=create
amachinery cab pulley cre ins=idler use=create
amachinery cab anc cre ins=load use=create
amachinery cab cab cre ins=line use=create
amachinery cab pulley_p par ins=groove sys=hoistLine wid=14 dep=2 rad=1 ang=30 hertz_K=10000 hertz_E=1 hertz_Cm=0.1 friction_Mu=0 friction_Vt=20
amachinery cab anc par ins=fixed sys=hoistLine ref=ground.terminal len=(NONE)
amachinery cab pulley par ins=idler sys=hoistLine ref=carriage.cm con=rev dia=50 pro=groove ine=geo den=7.8e-6 axi_rot=0,0,0 fli=off
amachinery cab anc par ins=load sys=hoistLine ref=ground.end_mount len=(NONE)
amachinery cab cab par ins=line sys=hoistLine beg=fixed tra=idler end=load dia=2 den=7.8E-6 you=200000 rkx=1 rkb=1e-4 rkt=1e-3 dam=1e-8 vel=0 pre=100 sol=aut for=sim gra=off ine=off dis=off mes=0.15 zon=all del=800 pul=0,1,2,3,4,5,6 spa=0,1,2,3,4,5,6
simulation single_run transient model_name=.hoist type=dynamic initial_static=yes end_time=0.01 step_size=0.0001
