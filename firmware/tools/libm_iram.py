"""Links the float maths the effects call every pixel from internal RAM instead of flash (0.9.11).

On a short stick each pixel of most effects calls the library (cosf, sinf, powf, expf, sqrtf and
the float division __divsf3), and code run from flash goes through a two-way cache. When an effect,
a helper it calls and one of these library routines fall on the same cache lines they evict one
another every pixel, and where they fall changes with every build: in 0.9.10 Chase drew in 5.6 ms
instead of about 2, and a build that fixed Chase alone made Ripple and Beat Relay twice as slow.
With the library in internal RAM only the effect and its helpers are left in flash.

The library's own object files are used, unchanged: copied out of libm_nano.a and libgcc.a, their
.text and .literal sections renamed into .iram1 (the linker script puts .iram1.* in internal RAM)
and linked before the libraries, so the same instructions run and every result is the same.
Constant tables (.rodata) stay in flash.
"""
import os
import subprocess

Import("env")  # noqa: F821  (provided by PlatformIO)

LIBM = ["lib_a-sf_cos.o", "lib_a-sf_sin.o", "lib_a-kf_cos.o", "lib_a-kf_sin.o", "lib_a-ef_rem_pio2.o",
        "lib_a-wf_pow.o", "lib_a-ef_pow.o", "lib_a-sf_scalbn.o", "lib_a-sf_fabs.o", "lib_a-sf_finite.o",
        "lib_a-sf_rint.o", "lib_a-sf_nan.o", "lib_a-wf_exp.o", "lib_a-ef_exp.o", "lib_a-wf_sqrt.o",
        "lib_a-sf_floor.o"]
LIBGCC = ["_divsf3.o", "_sqrtf.o"]

cc = env.subst("$CC")  # noqa: F821
bindir = os.path.dirname(env.WhereIs(cc) or cc)  # noqa: F821
prefix = os.path.join(bindir, os.path.basename(cc)[:-len("gcc")])  # xtensa-esp32-elf-


def library(name):
    return subprocess.check_output([cc, "-print-file-name=" + name], text=True).strip()


out = os.path.join(env.subst("$BUILD_DIR"), "libm_iram")  # noqa: F821
os.makedirs(out, exist_ok=True)
objs = []
for lib, members in ((library("libm_nano.a"), LIBM), (library("libgcc.a"), LIBGCC)):
    if not os.path.isabs(lib) or not os.path.exists(lib):
        raise SystemExit("libm_iram: library not found: " + lib)
    subprocess.check_call([prefix + "ar", "x", lib] + members, cwd=out)
    for m in members:
        src = os.path.join(out, m)
        dst = os.path.join(out, "iram_" + m)
        heads = subprocess.check_output([prefix + "objdump", "-h", src], text=True).split("\n")
        renames = []
        for line in heads:
            parts = line.split()
            if len(parts) > 1 and parts[0].isdigit():
                sec = parts[1]
                if sec == ".literal" or sec.startswith(".literal."):
                    renames += ["--rename-section", "%s=.iram1.libm%s" % (sec, sec)]
                elif sec == ".text" or sec.startswith(".text."):
                    renames += ["--rename-section", "%s=.iram1.libm%s" % (sec, sec)]
        subprocess.check_call([prefix + "objcopy"] + renames + [src, dst])
        os.remove(src)
        objs.append(dst)

env.Append(LINKFLAGS=objs)  # noqa: F821
print("libm_iram: %d library objects linked from internal RAM" % len(objs))
