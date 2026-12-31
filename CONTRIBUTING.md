# Contributing to DEADLINE: ASHWOOD

Thank you for your interest in contributing!

## How to Contribute
1. Fork the repository and create a feature branch from `main`.
2. Keep changes focused, clean, and well-tested on Windows and/or Android.
3. Run verification checks before opening a Pull Request:
   - Windows: `blood check .` and `blood test .`
   - Android: `./android/build_android.ps1`
4. Document any new assets with verified source URLs and licenses in `docs/ASSET_CREDITS.md`.

## Rules
- Never commit secrets, personal paths, signing keystores (`debug.keystore`), or unlicensed assets.
- Keep commits clear and concise.
- Report honest test results (specify whether tested on a physical device or only compiled).
