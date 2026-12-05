"""Synthesize short mono surface impacts for positional playback."""
import math
import random
import struct
import wave
from pathlib import Path


def bake(name, seed, directory):
    rng = random.Random(seed)
    rate = 24000
    tau = math.tau
    modes = {"metal": (1340, 2217, 3441), "wood": (244, 481, 850)}
    drops = [(rng.uniform(.009, .13), rng.uniform(560, 1850)) for _ in range(10)]
    samples = []
    low = previous = 0.
    for i in range(rate // 3):
        t = i / rate
        noise = rng.uniform(-1, 1)
        low += .24 * (noise-low)
        snap = (noise-previous) * math.exp(-t*205)
        previous = noise
        if name in modes:
            decay = 20 if name == "metal" else 45
            tone = sum(math.sin(tau*f*t) * math.exp(-t*(decay+7*j))/(j+1)
                       for j, f in enumerate(modes[name]))
            sample = .55*snap + .45*tone
        elif name == "stone":
            grit = .56 + .44*math.sin(87*t)**2
            sample = .7*snap + grit*(.62*noise+.55*low)*math.exp(-t*37)
        else:
            sample = low*math.exp(-t*37) + .1*snap
            for delay, freq in drops:
                dt = t-delay
                if 0 < dt < .1:
                    hz = freq*(.52 if name == "slime" else 1)
                    sample += .28*(1-math.exp(-dt*520))*math.exp(-dt*62)*math.sin(tau*hz*dt*(1+4*dt))
        samples.append(sample * (1-math.exp(-t*2200)))
    gain = 24200/max(map(abs, samples))
    with wave.open(str(directory / (name+".wav")), "wb") as out:
        out.setparams((1, 2, rate, 0, "NONE", "not compressed"))
        out.writeframes(struct.pack(f"<{len(samples)}h", *(round(s*gain) for s in samples)))


if __name__ == "__main__":
    directory = Path(__file__).resolve().parents[2] / "game/quake/impacts"
    directory.mkdir(parents=True, exist_ok=True)
    for seed, name in enumerate(("metal", "stone", "wood", "water", "slime"), 471):
        bake(name, seed, directory)
