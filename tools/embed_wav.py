"""PlatformIO pre-build: put data/music_10s.wav in flash as .rodata.

Passing a binary straight to the linker drops it in .data (RAM), which does not
fit; objcopy with --rename-section puts it in .rodata, which lives in flash on
the RP2040. The resulting object is appended to the link line, and the bytes are
reachable as _binary_data_music_10s_wav_start/_end.
"""
Import("env")
import os, subprocess

project = env.subst("$PROJECT_DIR")
src_rel = os.path.join("data", "music_10s.wav")   # relative: keeps the symbol name short
src = os.path.join(project, src_rel)
obj = os.path.join(env.subst("$BUILD_DIR"), "music_10s.o")
objcopy = os.path.join(env.subst("$PIOPACKAGES_DIR"), "toolchain-rp2040-earlephilhower",
                       "bin", "arm-none-eabi-objcopy")
if not os.path.exists(objcopy):
    objcopy = "arm-none-eabi-objcopy"

def build_obj(*_args, **_kwargs):
    if os.path.exists(obj) and os.path.getmtime(obj) > os.path.getmtime(src):
        return
    os.makedirs(os.path.dirname(obj), exist_ok=True)
    subprocess.check_call([objcopy, "-I", "binary", "-O", "elf32-littlearm", "-B", "arm",
                           "--rename-section", ".data=.rodata,alloc,load,readonly,data,contents",
                           src_rel, obj], cwd=project)
    print("embed_wav: %s -> .rodata" % os.path.basename(src))

env.AddPreAction("$BUILD_DIR/${PROGNAME}.elf", build_obj)
env.Append(LINKFLAGS=[obj])
