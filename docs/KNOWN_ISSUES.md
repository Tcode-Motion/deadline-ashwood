# Known Issues & Honest Limitations

1. **Voice Announcements for Sun Breathing:** Because `android/build_android.ps1` uses pure NDK without `javac`/Android `TextToSpeech`, spoken English form announcements are not yet linked. Forms currently play synthesized `BREATH_IN`, `VOICE_CHANT`, `VOCAL_KIAI`, `SUN_IGNITE`, and `KATANA_SWING` audio alongside the HUD callout banner.
2. **Blocky Animated Character/Zombie Art:** Current animated characters/zombies use the working rigged `_backup_voxel` `.glb` set to prevent T-posing. Any legally licensed rigged `.glb` models can be dropped into `assets/characters/` or `assets/zombies/` as a future art upgrade.
3. **Android vs Windows Feature Parity:** The latest Android polish (2-hour day-night cycle with `DAY #` counter, Katana + 12 Sun Breathing forms, zombie car destruction, redesigned touch controls, `OBJ` tracker, atomic saves) lives in `android/jni/android_main.c`. Porting those additions to the Windows D3D11 build is planned for a follow-up release.
4. **No Automated Cloud CI:** Builds are currently run locally via PowerShell (`build_android.ps1` and `blood build`).
