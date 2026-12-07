"""Build the Android (arm64-v8a) host runtime and game shared libraries into build-android/.

    python3 scripts/build_runtime_android.py [--skip-so] [--host-opt=O2] [--jobs=N]

Outputs:
  1. build-android/libgame.so:         build-android/obj/*.o (TOOLCHAIN=android scripts/compile_main.py) + runtime/game_shim.c
  2. build-android/obj_host/*.o:       HOST_SOURCES + runtime/linux/{win32_compat.c,waveout_sdl.c,gl_stubs.c}
  3. build-android/libmain.so:         Android SDL3 shared library entry point (SDL_main) for SDLActivity
  4. build-android/libSDL3.so:         copied from deps/android/libSDL3.so
  5. build-android/libssbu_glslang.so: copied from deps/android/libssbu_glslang.so
"""
import ast
import concurrent.futures
import os
import shutil
import subprocess
import sys
import time

os.environ['TOOLCHAIN'] = 'android'
import toolchain  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
RT, GENRT, RTLX = os.path.join(ROOT, 'runtime'), os.path.join(ROOT, 'runtime', 'gen'), os.path.join(ROOT, 'runtime', 'linux')
OUT = toolchain.OUT
OBJ, OBJH = toolchain.OBJ, os.path.join(OUT, 'obj_host')
GAME_SO = os.path.join(OUT, 'libgame.so')
MAIN_SO = os.path.join(OUT, 'libmain.so')
CC = toolchain.CC
STRIP = os.path.join(toolchain.BIN, 'llvm-strip')


def host_sources():
    tree = ast.parse(open(os.path.join(ROOT, 'scripts', 'build_runtime.py'), encoding='utf-8').read())
    for node in tree.body:
        if isinstance(node, ast.Assign) and any(getattr(t, 'id', None) == 'HOST_SOURCES' for t in node.targets):
            return list(ast.literal_eval(node.value))
    raise SystemExit('HOST_SOURCES not found in scripts/build_runtime.py')


SDL3_INC = os.path.join(toolchain.DEPS, 'android', 'SDL3', 'include')
if not os.path.exists(os.path.join(SDL3_INC, 'SDL3', 'SDL.h')):
    SDL3_INC = os.path.join(toolchain.DEPS, 'SDL3-src', 'include')
VK_INC = os.path.join(toolchain.DEPS, 'Vulkan-Headers', 'include')

HOST_FLAGS = ['-O3', '-flto=thin', '-mtune=cortex-a76', '-g0', '-w', '-fno-strict-aliasing', '-D_GNU_SOURCE'] + toolchain.EXTRA + [
    '-I', RTLX, '-I', RT, '-I', GENRT,
    '-Dfn_table=(*game_fn_table_p)', '-Dfn_table_count=(*game_fn_table_count_p)',
    '-Ddyn_syms=(*game_dyn_syms_p)', '-Ddyn_sym_count=(*game_dyn_sym_count_p)',
    '-I', SDL3_INC, '-I', VK_INC]


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True, errors='replace')
    return r.returncode, r.stdout + r.stderr


def link_game_so():
    objs = sorted(os.path.join(OBJ, n) for n in os.listdir(OBJ) if n.endswith('.o'))
    if not objs:
        print('libgame.so: no objects in %s: run TOOLCHAIN=android python3 scripts/compile_main.py first' % OBJ)
        return 1
    rsp = os.path.join(OUT, 'game_so.rsp')
    with open(rsp, 'w') as f:
        f.writelines('"%s"\n' % o.replace('\\', '/') for o in objs)
    t = time.time()
    code, out = run(CC + ['-shared', '-O2', '-w'] + toolchain.EXTRA + toolchain.LIFTED_EXTRA + [
        '-Wl,-z,max-page-size=16384',
        '-I', RT, os.path.join(RT, 'game_shim.c'),
        '@' + rsp, '-Wl,-soname,libgame.so', '-lm', '-lc', '-o', GAME_SO])
    if not code and os.path.exists(STRIP):
        run([STRIP, '--strip-debug', GAME_SO])
    print('libgame.so: exit %d in %.0fs, %d objects%s' % (
        code, time.time() - t, len(objs),
        ', %.1f MB' % (os.path.getsize(GAME_SO) / 2 ** 20) if not code else ''))
    if code:
        print(out[-4000:])
    return code


def compile_host(name):
    src = os.path.join(RT, name)
    obj = os.path.join(OBJH, os.path.basename(name)[:-2] + '.o')
    code, out = run(CC + ['-c'] + HOST_FLAGS + [src, '-o', obj])
    return name, obj, code, out


def build_glslang_so():
    glsl_so = os.path.join(toolchain.DEPS, 'android', 'libssbu_glslang.so')
    shim_src = os.path.join(RT, 'vk_glslang_shim.c')
    glsl_build = os.path.join(toolchain.DEPS, 'android', 'build', 'glslang')
    lib_a = os.path.join(glsl_build, 'glslang', 'libglslang.a')
    if not os.path.exists(lib_a):
        return glsl_so
    if os.path.exists(glsl_so) and os.path.getmtime(glsl_so) >= os.path.getmtime(shim_src):
        return glsl_so
    shim_o = os.path.join(OBJH, 'vk_glslang_shim.o')
    inc = os.path.join(toolchain.DEPS, 'glslang-src')
    run(CC + ['-O2', '-fPIC', '-I', inc, '-c', shim_src, '-o', shim_o])
    cxx = [os.path.join(toolchain.BIN, 'aarch64-linux-android29-clang++')]
    archives = [
        lib_a,
        os.path.join(glsl_build, 'glslang', 'libMachineIndependent.a'),
        os.path.join(glsl_build, 'glslang', 'libGenericCodeGen.a'),
        os.path.join(glsl_build, 'glslang', 'OSDependent', 'Unix', 'libOSDependent.a'),
        os.path.join(glsl_build, 'SPIRV', 'libSPIRV.a'),
        os.path.join(glsl_build, 'glslang', 'libglslang-default-resource-limits.a'),
    ]
    code, out = run(cxx + ['-shared', '-Wl,-soname,libssbu_glslang.so', '-Wl,-z,max-page-size=16384',
                           '-static-libstdc++', shim_o] + archives + ['-lm', '-lc', '-o', glsl_so])
    if not code and os.path.exists(STRIP):
        run([STRIP, '--strip-debug', glsl_so])
    elif code:
        print('libssbu_glslang.so link failed:\n%s' % out[-2000:])
    return glsl_so


def build_adrenotools_libs():
    src = os.path.join(toolchain.DEPS, 'libadrenotools-src')
    bld = os.path.join(toolchain.DEPS, 'android', 'build', 'libadrenotools')
    dst_dir = os.path.join(toolchain.DEPS, 'android')
    mapping = [
        ('libadrenotools.so', os.path.join(bld, 'libadrenotools.so')),
        ('libhook_impl.so', os.path.join(bld, 'src', 'hook', 'libhook_impl.so')),
        ('libmain_hook.so', os.path.join(bld, 'src', 'hook', 'libmain_hook.so')),
        ('libfile_redirect_hook.so', os.path.join(bld, 'src', 'hook', 'libfile_redirect_hook.so')),
        ('libgsl_alloc_hook.so', os.path.join(bld, 'src', 'hook', 'libgsl_alloc_hook.so')),
    ]
    out_paths = [os.path.join(dst_dir, name) for name, _ in mapping]
    if all(os.path.exists(p) for p in out_paths):
        return out_paths
    if not os.path.exists(os.path.join(src, 'CMakeLists.txt')):
        return []
    if not all(os.path.exists(built) for _, built in mapping):
        ndk_tc = os.path.join(toolchain.DEPS, 'android-ndk', 'build', 'cmake', 'android.toolchain.cmake')
        code, out = run([
            'cmake', '-S', src, '-B', bld, '-G', 'Ninja',
            '-DCMAKE_TOOLCHAIN_FILE=' + ndk_tc,
            '-DANDROID_ABI=arm64-v8a',
            '-DANDROID_PLATFORM=android-29',
            '-DANDROID_STL=c++_static',
            '-DBUILD_SHARED_LIBS=ON',
            '-DCMAKE_BUILD_TYPE=Release',
            '-DCMAKE_SHARED_LINKER_FLAGS=-Wl,-z,max-page-size=16384',
        ])
        if code:
            print('libadrenotools cmake failed:\n%s' % out[-2000:])
            return []
        code, out = run(['ninja', '-C', bld])
        if code:
            print('libadrenotools build failed:\n%s' % out[-2000:])
            return []
    for name, built in mapping:
        dst = os.path.join(dst_dir, name)
        shutil.copy2(built, dst)
        if os.path.exists(STRIP):
            run([STRIP, '--strip-debug', dst])
    return out_paths


def main():
    jobs = next((int(a[7:]) for a in sys.argv[1:] if a.startswith('--jobs=')), 16)
    for a in sys.argv[1:]:
        if a.startswith('--host-opt='):
            HOST_FLAGS[0] = '-' + a[11:]
    os.makedirs(OBJH, exist_ok=True)
    if '--skip-so' not in sys.argv and link_game_so():
        return 1
    srcs = host_sources() + ['linux/win32_compat.c', 'linux/waveout_sdl.c', 'linux/gl_stubs.c']
    t = time.time()
    objs, failed = [], []
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        for name, obj, code, out in pool.map(compile_host, srcs):
            if code:
                failed.append((name, out))
            else:
                objs.append(obj)
    print('host: %d of %d files compiled for Android (arm64-v8a) in %.1fs' % (len(objs), len(srcs), time.time() - t))
    if failed:
        for name, out in failed:
            print('==== %s\n%s' % (name, out[-2000:]))
        return 1
    if '--skip-so' in sys.argv and not os.path.exists(GAME_SO):
        print('host compile check succeeded (pass without --skip-so after compile_main.py to link libmain.so)')
        return 0
    sdl_so = os.path.join(toolchain.DEPS, 'android', 'libSDL3.so')
    glsl_so = build_glslang_so()
    adreno_sos = build_adrenotools_libs()
    for dep in [sdl_so, glsl_so] + adreno_sos:
        if os.path.exists(dep):
            shutil.copy2(dep, os.path.join(OUT, os.path.basename(dep)))
    code, out = run(CC + ['-shared', '-flto=thin', '-Wl,-Bsymbolic-functions', '-Wl,-soname,libmain.so', '-Wl,-z,max-page-size=16384'] +
                    objs + [GAME_SO, os.path.join(OUT, 'libSDL3.so'), '-llog', '-ldl', '-lm', '-lc', '-o', MAIN_SO])
    print('libmain.so: link exit %d' % code)
    if code:
        print(out[-6000:])
        return code
    print('%s: %.1f MB (TOOLCHAIN=android)' % (MAIN_SO, os.path.getsize(MAIN_SO) / 2 ** 20))
    return 0


if __name__ == '__main__':
    sys.exit(main())
