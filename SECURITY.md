# Security Policy

## Reporting a Vulnerability
If you discover a security issue (e.g., unsafe file handling, buffer overflow, or malicious asset), please do **not** open a public issue with exploit details.

Instead:
1. Contact the repository maintainers privately with steps to reproduce.
2. Allow reasonable time for a fix and verification before public disclosure.

## Release Hygiene
- Release APKs should be signed with your own private keystore (never commit `.keystore` files or passwords).
- Verify third-party asset sources and licenses before bundling them.
