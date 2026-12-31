# Pure NDK + Build-Tools Android APK builder (NO Android Studio required!)
# Produces signed installable: build\android\deadline-ashwood-debug.apk
$ErrorActionPreference = "Stop"

$Root       = "c:\Users\Tanmoy\OneDrive\Documents\blood test\deadline_ashwood"
$AndroidDir = "$Root\android"
$OutDir     = "$Root\build\android"
$Stage      = "$AndroidDir\_stage"

$Sdk        = if (Test-Path "C:\AndroidSDK\build-tools\35.0.0") { "C:\AndroidSDK" } else { "C:\Android" }
$Ndk        = "$Sdk\ndk\27.1.12297006"
$BuildTools = "$Sdk\build-tools\35.0.0"
$Platform   = "$Sdk\platforms\android-35\android.jar"
$Cc         = "$Ndk\toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android28-clang.cmd"
$GlueDir    = "$Ndk\sources\android\native_app_glue"

$Aapt2      = "$BuildTools\aapt2.exe"
$Zipalign   = "$BuildTools\zipalign.exe"
$Apksigner  = "$BuildTools\apksigner.bat"
$Keytool    = "C:\Program Files\Eclipse Adoptium\jdk-21.0.12.8-hotspot\bin\keytool.exe"

Write-Host "=== [1/5] Preparing staging directories ==="
Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $Stage
New-Item -ItemType Directory -Force -Path "$Stage\lib\arm64-v8a", "$Stage\assets", $OutDir | Out-Null

# Copy all 28 CC0 GLB assets into APK assets/ (skip _backup_voxel!)
Copy-Item -Recurse -Force "$Root\assets\*" "$Stage\assets\"
Remove-Item -Recurse -Force -ErrorAction SilentlyContinue "$Stage\assets\_backup_voxel"

Write-Host "=== [2/5] Compiling Android native host (libashwood_android.so, arm64-v8a, GLES 3.0 + miniaudio) ==="
$env:Path = "$Ndk\toolchains\llvm\prebuilt\windows-x86_64\bin;" + $env:Path
& $Cc -shared -fPIC -O2 -std=c17 `
    -DANDROID -D__ANDROID__ `
    -I"$Root\native" -I"$Root\native\third_party" -I"$GlueDir" -I"$AndroidDir\jni" `
    "$GlueDir\android_native_app_glue.c" `
    "$AndroidDir\jni\android_main.c" `
    "$AndroidDir\jni\gles3_render.c" `
    "$AndroidDir\jni\gltf_gles3.c" `
    "$Root\native\audio_engine.c" `
    -u ANativeActivity_onCreate `
    -landroid -llog -lEGL -lGLESv3 -lm -ldl -pthread -lOpenSLES `
    -o "$Stage\lib\arm64-v8a\libashwood_android.so"

if ($LASTEXITCODE -ne 0) { throw "NDK clang failed compiling libashwood_android.so" }
Write-Host "Built libashwood_android.so: $([math]::Round((Get-Item "$Stage\lib\arm64-v8a\libashwood_android.so").Length / 1KB, 1)) KB"

Write-Host "=== [3/5] Compiling launcher icons & packaging APK resources with aapt2 ==="
$ResZip = "$Stage\compiled_res.zip"
& $Aapt2 compile --dir "$AndroidDir\res" -o $ResZip
if ($LASTEXITCODE -ne 0) { throw "aapt2 compile res failed" }
& $Aapt2 link `
    -o "$Stage\unaligned.apk" `
    -I $Platform `
    --manifest "$AndroidDir\AndroidManifest.xml" `
    $ResZip `
    --auto-add-overlay
if ($LASTEXITCODE -ne 0) { throw "aapt2 link failed" }

Write-Host "=== [4/5] Adding native arm64-v8a libs & assets with POSIX forward slashes ==="
# Add lib/ + assets/ with strict forward slashes so AAssetManager finds ALL 24 GLBs!
$ZipPy = @"
import zipfile, os
apk = r'$Stage\unaligned.apk'
stage = r'$Stage'
with zipfile.ZipFile(apk, 'a', compression=zipfile.ZIP_STORED) as z:
    for folder in ['lib', 'assets']:
        base = os.path.join(stage, folder)
        for root, _, files in os.walk(base):
            for fn in files:
                full = os.path.join(root, fn)
                arc = os.path.relpath(full, stage).replace('\\\\', '/')
                z.write(full, arc)
print('Packed lib + assets with POSIX slashes')
"@
python -c $ZipPy
if ($LASTEXITCODE -ne 0) { throw "python zip assets failed" }

Write-Host "=== [5/5] Aligning & signing debug APK ==="
$Aligned = "$Stage\aligned.apk"
& $Zipalign -f -p 4 "$Stage\unaligned.apk" $Aligned
if ($LASTEXITCODE -ne 0) { throw "zipalign failed" }

$Keystore = "$AndroidDir\debug.keystore"
if (-not (Test-Path $Keystore)) {
    & $Keytool -genkey -v -keystore $Keystore -storepass android -alias androiddebugkey -keypass android `
        -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Ashwood3D,O=Ashwood,C=IN" | Out-Null
}

$FinalApk = "$OutDir\deadline-ashwood-debug.apk"
& $Apksigner sign --ks $Keystore --ks-pass pass:android --key-pass pass:android --out $FinalApk $Aligned
if ($LASTEXITCODE -ne 0) { throw "apksigner failed" }

Write-Host "=== SUCCESS! APK READY: $FinalApk ($([math]::Round((Get-Item $FinalApk).Length / 1MB, 2)) MB) ==="
