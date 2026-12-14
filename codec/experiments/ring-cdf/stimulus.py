"""Small, independent synthetic YUV420p8 development stimuli. No real inputs."""
from random import Random

W, H, FRAMES = 194, 114, 7
FAMILIES = ("pan", "grain", "detail", "cut")


def scene(family, seed):
    """One latent field per channel; changing history for each family.

    Coordinates are quarter luma pixels; use integer interpolation and no
    platform-specific sin/cos, external libraries or video transcoding.
    """
    planes = []
    for channel in range(3):
        rng = Random(seed * 16 + 4 * FAMILIES.index(family) + channel)
        lattice = rng.randbytes(256 * 256)
        phases = list(rng.randbytes(8))
        grain = rng.randbytes(3 * W * H * FRAMES)
        planes.append((lattice, phases, grain))

    result = bytearray()
    for t in range(FRAMES):
        for channel, (tile, phases, noise) in enumerate(planes):
            stride = 2 if channel else 1
            phase = phases[0]
            grain_index = 3 * t * W * H

            def field(u, v, step):
                i, x = divmod(u, step)
                j, y = divmod(v, step)
                a, b = (j & 255) * 256, ((j + 1) & 255) * 256
                c, d = i & 255, (i + 1) & 255
                f = tile[a + c] * (step - x) + tile[a + d] * x
                g = tile[b + c] * (step - x) + tile[b + d] * x
                return (f * (step - y) + g * y) // (step * step) - 128

            for y in range(0, H, stride):
                for x in range(0, W, stride):
                    u, v = 4*x + 9*t + 115, 4*y - 3*t + 163
                    if family == "pan":
                        # Camera drift past a separately moving occluder.
                        z = field(u, v, 144) + field(u, v, 39) // 4
                        if (x-48-6*t)**2 + (y-57+t)**2 < 32**2:
                            z = field(4*x-24*t, 4*y+4*t, 51)//3 + phase//2 - 64
                    elif family == "grain":
                        # Scene-dependent fresh grain and stationary column bias.
                        base = field(u, v, 108) * 3 // 5
                        shot = sum(noise[grain_index:grain_index+3]) - 382
                        grain_index += 3
                        z = base + shot*(35+base//4)//128 + (tile[x]-128)//24
                    elif family == "detail":
                        # Several structure scales at once, a non-rigid warp
                        # and a bright glint traversing the picture.
                        u += (x-97)*t//32 + y*t//48
                        v -= (y-57)*t//35
                        z = (field(u, v, 5)*3 + field(u, v, 12)*2 + field(u, v, 60))//5
                        if abs((x-110+t*5)*3 + (y-50)*2) < 17:
                            z += 60
                    else:
                        # Independent palettes before/after a hard cut.
                        idx = 4*int(t >= 3)
                        k = ((x+3*t)//41 + (y-2*t)//27) % 3
                        if (x-75-7*t)**2 + (y-52)**2 < 34**2:
                            k = 3
                        z = phases[k+idx]-128
                    result.append(max(0, min(255, 128+(z*3//5 if channel else z))))
    assert len(result) == W*H*FRAMES*3//2
    return bytes(result)
