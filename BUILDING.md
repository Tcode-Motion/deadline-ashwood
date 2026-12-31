# Building DEADLINE: ASHWOOD

## Prerequisites

### Windows
- **Blood** compiler (`0.0.28` or newer) on `PATH`
- **LLVM / Clang** (for native C modules)
- Windows 10/11 SDK

### Android (No Android Studio Required)
- **Android NDK** `27.1.12297006`
- **Android SDK Build-Tools** `35.0.0` & Platform `android-35`
- **JDK 21** (for `keytool`)
- **Python 3** (used by `build_android.ps1` to pack assets with POSIX forward slashes)
- **ADB** (optional, for installing onto a physical device)

## Build Commands

### Windows
```powershell
blood check .
blood test .
blood build
```
Output executable: `build/windows/deadline-ashwood.exe`

### Android APK
```powershell
.\android\build_android.ps1
```
Output signed debug APK: `build/android/deadline-ashwood-debug.apk`

Install on a connected device:
```powershell
adb install -r build/android/deadline-ashwood-debug.apk
adb shell am start -n com.ashwood.deadline3d/android.app.NativeActivity
```
