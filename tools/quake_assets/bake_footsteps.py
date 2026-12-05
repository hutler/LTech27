"""Bake the demo's mono footstep bank with the Python standard library."""
import math
import random
import struct
import wave
from pathlib import Path

OUT = Path(__file__).resolve().parents[2] / "game/quake/footsteps"
RATE = 24000


def bake(material, index, seed):
    rng = random.Random(seed)
    modes = {"metal": (278, 535, 914, 1463), "wood": (129, 224, 377),
             "stone": (95, 169), "water": (161, 303), "slime": (77, 132)}
    wet = material in ("water", "slime")
    pitch = rng.uniform(.92, 1.08)
    toe = rng.uniform(.055, .083)
    droplets = [(rng.uniform(.025, .16), rng.uniform(390, 1600)*pitch) for _ in range(13)]
    slow = fast = prev = 0.
    samples = []
    for i in range(round(RATE * .49)):
        t = i/RATE
        noise = rng.uniform(-1, 1)
        slow += .075 * (noise-slow)
        fast += .46 * (noise-fast)
        env = (1-math.exp(-t*630))*math.exp(-t*24)
        heel = env*(.32*math.sin(math.tau*pitch*(74*t + .77*(1-math.exp(-35*t)))) + .48*slow)
        tt = max(0., t-toe)
        scuff = (1-math.exp(-tt*180))*math.exp(-tt*37)
        s = heel + scuff*(.36*fast + .12*noise)
        for j,hz in enumerate(modes[material]):
            decay = {"metal": 14, "wood": 25, "stone": 43, "water": 35, "slime": 25}[material]
            s += (.22/(j+1))*(1-math.exp(-t*950))*math.exp(-t*decay)*math.sin(math.tau*hz*pitch*t)
        if material == "stone":
            s += (env+.76*scuff)*(.33*(noise-prev)+.25*fast)
        if wet:
            s = s*.34 + (.75 if material == "water" else .45)*(env+scuff)*fast
            for start, freq in droplets:
                dt = t-start
                if 0 < dt < .085:
                    f = freq if material == "water" else freq*.42
                    s += .13*(1-math.exp(-dt*540))*math.exp(-dt*64)*math.sin(math.tau*f*dt*(1+3.1*dt))
        prev = noise
        samples.append(s)
    gain = 23000 / max(abs(s) for s in samples)
    with wave.open(str(OUT / f"{material}{index+1}.wav"), "wb") as w:
        w.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        w.writeframes(struct.pack(f"<{len(samples)}h", *(round(s*gain) for s in samples)))


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for k, name in enumerate(("metal","stone","wood","water","slime")):
        for i in range(3):
            bake(name, i, 9983*k+i)
