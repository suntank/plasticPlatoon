"""Package the ndk-build outputs and SDL2 Java sources for local sideloading."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import sys
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile


ANDROID = Path(__file__).resolve().parent
OUTPUT = ANDROID.parent / "build/android/PlasticPlatoonVR-debug.apk"
NATIVE = ("SDL2", "main", "game", "ref_gles3", "openxr_loader")


def run(*args):
    subprocess.run(args, check=True)


def build(stage, sdk, sdl, loader, key):
    tools = sdk / "build-tools/35.0.0"
    platform = sdk / "platforms/android-34/android.jar"
    java = sdl / "android-project/app/src/main/java/org/libsdl/app"
    libraries = [ANDROID / f"libs/arm64-v8a/lib{name}.so" for name in NATIVE]
    notices = {
        "PlasticPlatoon.txt": ANDROID.parent / "LICENSE",
        "Assets.md": ANDROID.parent / "ASSET-LICENSE.md",
        "SDL2.txt": sdl / "LICENSE.txt",
        "OpenXR.txt": loader / "META-INF/LICENSE",
    }
    for path in (platform, tools / "aapt2", java / "SDLActivity.java", *libraries, *notices.values()):
        if not path.is_file():
            raise SystemExit(f"Missing {path}. Check the Android SDK, SDL2, OpenXR and ndk-build outputs.")

    # Only ship project data. The desktop output may also contain local
    # saves, downloaded content, configs and native desktop libraries.
    base = ANDROID.parent / "release/baseq2"
    source = ANDROID.parent / "baseq2"
    data = [base / "plastic-platoon.pk3", base / "tuning/default.json"]
    sys.path.insert(0, str(ANDROID.parent / "tools/assets"))
    from demo_maps import MISSIONS, verify_demo
    verify_demo(base)
    data.extend(base / name for name in MISSIONS)
    data.extend(base / path.relative_to(source) for path in sorted(source.glob("music/*.ogg")))
    for path in data:
        if not path.is_file():
            raise SystemExit(f"Missing {path}. Run make assets first.")

    classes = stage / "classes"
    classes.mkdir()
    # Some modular JDK installations include the compiler without a javac shim.
    javac = ["javac"] if shutil.which("javac") else ["java", "-m", "jdk.compiler/com.sun.tools.javac.Main"]
    boot = os.pathsep.join(map(str, (platform, tools / "core-lambda-stubs.jar")))
    run(*javac, "-encoding", "UTF-8", "-source", "8", "-target", "8", "-Xlint:-options",
        "-bootclasspath", boot, "-d", classes, *sorted(java.glob("*.java")),
        ANDROID / "PlatoonActivity.java", ANDROID / "GameData.java")
    run(tools / "d8", "--min-api", "29", "--lib", platform,
        "--output", stage, *sorted(classes.rglob("*.class")))

    icon = stage / "res/drawable/platoon.png"
    icon.parent.mkdir(parents=True)
    shutil.copyfile(ANDROID.parent / "packaging/branding/plastic-platoon.png", icon)
    resources = stage / "res.zip"
    unsigned = stage / "unsigned.apk"
    aligned = stage / "aligned.apk"
    run(tools / "aapt2", "compile", "--dir", stage / "res", "-o", resources)
    run(tools / "aapt2", "link", "-I", platform, "--manifest", ANDROID / "AndroidManifest.xml",
        "-o", unsigned, resources)
    with ZipFile(unsigned, "a", compression=ZIP_DEFLATED) as apk:
        apk.write(stage / "classes.dex", "classes.dex")
        for path in data:
            apk.write(path, "assets/baseq2/" + path.relative_to(base).as_posix(), compress_type=ZIP_STORED)
        for library in libraries:
            apk.write(library, f"lib/arm64-v8a/{library.name}")
        for name, path in notices.items():
            apk.write(path, f"assets/licenses/{name}")
    run(tools / "zipalign", "4", unsigned, aligned)

    # Give local updates a stable signing identity separate from release keys.
    if not key.exists():
        key.parent.mkdir(parents=True, exist_ok=True)
        run("keytool", "-genkeypair", "-alias", "androiddebugkey", "-keyalg", "RSA",
            "-keysize", "2048", "-validity", "10000", "-dname", "CN=Plastic Platoon Debug",
            "-keystore", key, "-storepass", "android", "-keypass", "android")
    signed = stage / OUTPUT.name
    run(tools / "apksigner", "sign", "--ks", key, "--ks-key-alias", "androiddebugkey",
        "--ks-pass", "pass:android", "--v4-signing-enabled", "false", "--out", signed, aligned)
    run(tools / "apksigner", "verify", "--verbose", signed)
    run(tools / "zipalign", "-c", "4", signed)
    signed.replace(OUTPUT)
    print(OUTPUT)


if __name__ == "__main__":
    if not all(os.getenv(var) for var in ("ANDROID_HOME", "SDL_PATH", "OPENXR_PATH")):
        raise SystemExit("Set ANDROID_HOME to the SDK and SDL_PATH and OPENXR_PATH as in ndk-build.")
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    default_key = Path.home() / ".android/plastic-platoon-debug.keystore"
    with tempfile.TemporaryDirectory(dir=OUTPUT.parent) as temp:
        build(Path(temp), Path(os.environ["ANDROID_HOME"]), Path(os.environ["SDL_PATH"]),
              Path(os.environ["OPENXR_PATH"]), Path(os.environ.get("PP_DEBUG_KEYSTORE", default_key)))
