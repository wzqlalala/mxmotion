"""独立单自由度基准，单位 mm、s、N。2000 kg 等于 2 N·s²/mm。"""
from math import isclose


def run(k, c, cubic=0., v0=0., end=.18, h=.00001, bench=True):
    def slope(t, x, v):
        q = min(t / .18, 1.)
        load = 36000 * q*q*(3-2*q) if bench else 0.
        return v, (load-k*x-c*v-cubic*v**3)/2

    x, v = 0., v0
    peak_x = peak_f = 0.
    n = round(end/h)
    assert isclose(n*h, end)
    for i in range(n):
        t = i*h
        p, a = slope(t, x, v)
        q, b = slope(t+h/2, x+h*p/2, v+h*a/2)
        r, d = slope(t+h/2, x+h*q/2, v+h*b/2)
        s, e = slope(t+h, x+h*r, v+h*d)
        x += h*(p+2*q+2*r+s)/6
        v += h*(a+2*b+2*d+e)/6
        f = k*x+c*v+cubic*v**3
        peak_x, peak_f = max(peak_x, x), max(peak_f, f)
    return x, v, f, peak_x, peak_f


if __name__ == "__main__":
    print("x(mm) v(mm/s) F(N) max_x(mm) max_F(N)")
    for k, c in [(200, 20), (200, 40), (320, 20)]:
        for end in [.18, 2.]:
            a = run(k, c, end=end)
            b = run(k, c, h=.00002, end=end)
            assert max(abs(i-j) for i,j in zip(a,b)) < .001
            print(k, c, end, *("%.8f"%i for i in a))
    for c, cubic in [(0,0), (20,0), (10,.00025)]:
        def free(speed):
            return run(200, c, cubic, speed, end=.1, bench=False)[:3]
        assert all(abs(i+j)<1e-9 for i,j in zip(free(200),free(-200)))
        print("自由响应", c, cubic, free(200))
