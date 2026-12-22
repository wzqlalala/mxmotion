"""实际装配采用原车 STEP，保留工作平台转动副，台架单列展示轮槽。"""
from axle import *
CAR=CASE/'04_TB22J整车'
def produce(rigid=False):
    d=van(rig=rigid)
    m=d['motionData']
    name='全车刚体对照' if rigid else '飞臂共用参考体模态缩减'
    if not rigid:
        flex=m['autoFlexBodies'][0]
        flex.update(interfaceMode='SharedBody',name='上飞臂 · 三销共用参考体')
    d['description']='TB22J 越坎、爬坡、制动、回转与钢丝绳传力 · '+name
    m['scenarios'][0]['name']=name
    initial(m,36)['name']='工作斗与等效载荷 260 kg'
    tag='V02_' if rigid else 'V01_'
    p=CAR/(tag+name+'.motion.json')
    write(p,d)
    step=d['geometryExchange']['stepFile']
    if not (CAR/step).exists():shutil.copy2(REF/step,CAR/step)
    return p
if __name__=='__main__':
    for b in (False,True): print(produce(b))
