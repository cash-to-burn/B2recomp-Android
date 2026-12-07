"""Package build-android/{libSDL3.so,libssbu_glslang.so,libgame.so,libmain.so} into an installable Android APK
(build-android/B2recomp.apk) using only CLI Android SDK build-tools (aapt2, javac, d8, zipalign, apksigner).

    python3 scripts/build_apk.py
"""
import glob
import os
import shutil
import subprocess
import sys
import zipfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
DEPS = os.path.join(ROOT, 'deps')
OUT = os.path.join(ROOT, 'build-android')
APK_WORK = os.path.join(OUT, 'apk_work')
APK_OUT = os.path.join(OUT, 'B2recomp.apk')

BUILD_TOOLS = os.path.join(DEPS, 'android-sdk', 'build-tools', 'android-14')
ANDROID_JAR = os.path.join(DEPS, 'android-sdk', 'platforms', 'android-34', 'android.jar')
SDL_JAVA_DIR = os.path.join(DEPS, 'SDL3-src', 'android-project', 'app', 'src', 'main', 'java')
APP_DIR = os.path.join(ROOT, 'android')

AAPT2 = os.path.join(BUILD_TOOLS, 'aapt2')
D8 = os.path.join(BUILD_TOOLS, 'd8')
ZIPALIGN = os.path.join(BUILD_TOOLS, 'zipalign')
APKSIGNER = os.path.join(BUILD_TOOLS, 'apksigner')

LIBS = ('libSDL3.so', 'libssbu_glslang.so', 'libgame.so', 'libmain.so')
OPTIONAL_LIBS = ('libadrenotools.so', 'libhook_impl.so', 'libmain_hook.so', 'libfile_redirect_hook.so', 'libgsl_alloc_hook.so')


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print('FAILED: ' + ' '.join(cmd))
        print(r.stdout + r.stderr)
        sys.exit(r.returncode)


def main():
    for lib in LIBS:
        p = os.path.join(OUT, lib)
        if not os.path.isfile(p):
            sys.exit('Missing %s: run TOOLCHAIN=android python3 scripts/compile_main.py && python3 scripts/build_runtime_android.py first' % p)

    if os.path.exists(APK_WORK):
        shutil.rmtree(APK_WORK)
    classes_dir = os.path.join(APK_WORK, 'classes')
    gen_java_dir = os.path.join(APK_WORK, 'gen_java')
    os.makedirs(classes_dir, exist_ok=True)
    os.makedirs(gen_java_dir, exist_ok=True)

    # 1. Compile Android resources (if present) and link AndroidManifest.xml with aapt2
    unsigned_apk = os.path.join(APK_WORK, 'unaligned.apk')
    link_cmd = [AAPT2, 'link',
                '-o', unsigned_apk,
                '-I', ANDROID_JAR,
                '--manifest', os.path.join(APP_DIR, 'AndroidManifest.xml'),
                '--java', gen_java_dir]
    res_dir = os.path.join(APP_DIR, 'res')
    if os.path.isdir(res_dir):
        res_zip = os.path.join(APK_WORK, 'compiled_res.zip')
        run([AAPT2, 'compile', '--dir', res_dir, '-o', res_zip])
        link_cmd.append(res_zip)
    run(link_cmd)

    # 2. Compile SDL3 Java classes + B2recompActivity.java + R.java
    java_files = (
        glob.glob(os.path.join(SDL_JAVA_DIR, 'org', 'libsdl', 'app', '*.java')) +
        glob.glob(os.path.join(APP_DIR, 'java', '**', '*.java'), recursive=True) +
        glob.glob(os.path.join(gen_java_dir, '**', '*.java'), recursive=True)
    )
    run(['javac', '--release', '11', '-cp', ANDROID_JAR, '-d', classes_dir] + java_files)

    # 3. Convert .class files to classes.dex using d8
    class_files = glob.glob(os.path.join(classes_dir, '**', '*.class'), recursive=True)
    run([D8, '--min-api', '29', '--lib', ANDROID_JAR, '--output', APK_WORK] + class_files)

    # 4. Add classes.dex and lib/arm64-v8a/*.so into the APK
    with zipfile.ZipFile(unsigned_apk, 'a') as zf:
        zf.write(os.path.join(APK_WORK, 'classes.dex'), 'classes.dex', compress_type=zipfile.ZIP_DEFLATED)
        for lib in LIBS:
            # Store native libraries uncompressed so Android can mmap them directly
            zf.write(os.path.join(OUT, lib), 'lib/arm64-v8a/' + lib, compress_type=zipfile.ZIP_STORED)
        for lib in OPTIONAL_LIBS:
            p = os.path.join(OUT, lib)
            if os.path.isfile(p):
                zf.write(p, 'lib/arm64-v8a/' + lib, compress_type=zipfile.ZIP_STORED)

    # 5. Zipalign (page-align uncompressed .so files)
    aligned_apk = os.path.join(APK_WORK, 'aligned.apk')
    run([ZIPALIGN, '-f', '-p', '4', unsigned_apk, aligned_apk])

    # 6. Generate debug keystore if needed and sign APK with apksigner (v1 + v2 + v3)
    keystore = os.path.join(OUT, 'debug.keystore')
    if not os.path.exists(keystore):
        run(['keytool', '-genkeypair', '-v',
             '-keystore', keystore,
             '-storepass', 'android',
             '-alias', 'androiddebugkey',
             '-keypass', 'android',
             '-keyalg', 'RSA', '-keysize', '2048', '-validity', '10000',
             '-dname', 'CN=Android Debug,O=Android,C=US'])

    run([APKSIGNER, 'sign',
         '--ks', keystore,
         '--ks-pass', 'pass:android',
         '--key-pass', 'pass:android',
         '--ks-key-alias', 'androiddebugkey',
         '--out', APK_OUT,
         aligned_apk])

    print('APK built and signed successfully: %s (%.1f MB)' % (APK_OUT, os.path.getsize(APK_OUT) / 2 ** 20))


if __name__ == '__main__':
    main()
