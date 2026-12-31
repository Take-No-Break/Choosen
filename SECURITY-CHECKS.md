# Checks and known findings

## Automated checks

| Check | What it verifies |
|---|---|
| [CI](https://github.com/Take-No-Break/Choosen/actions/workflows/ci.yml) | Builds the Windows app and bundled interfaces, then runs the configured application self-tests. |
| [CodeQL](https://github.com/Take-No-Break/Choosen/actions/workflows/codeql.yml) | Analyzes C++, Java and JavaScript/TypeScript source. Findings appear in [code scanning](https://github.com/Take-No-Break/Choosen/security/code-scanning). |
| [Release checks](https://github.com/Take-No-Break/Choosen/actions/workflows/release-checks.yml) | Checks published download sizes, SHA-256 hashes, archive contents and documentation links. |

The README badges show workflow execution status on the public main branch. A successful CodeQL run means analysis completed; unresolved findings are listed separately below and in code scanning.

## Download results

The newest release is **0.24.0**. The 0.24.0 results below were recorded on 2026-12-30 for its exact files (APK 7f5a72f3…, EXE e2aa2ae6…). The Android APK and the EXE extracted from the published Windows ZIP were submitted. The ZIP itself was not submitted for a separate malware scan.

| File | Result |
|---|---|
| 0.24.0 Android APK | [0 / 68 detections](https://www.virustotal.com/gui/file/7f5a72f3a2faa43b81aa26b8d35c297113f724110861ff5249bac27f7c2ed19d/detection) |
| 0.24.0 Windows EXE inside the ZIP | [1 / 69 detections — investigation unresolved](https://www.virustotal.com/gui/file/e2aa2ae604e78ed845b8dc21a356ff43ad0416c9b4db895542bb760ed7fadc87/detection) |
| 0.23.0 Android APK (2026-12-30) | [0 / 68 detections](https://www.virustotal.com/gui/file/4a25a31f624f772657d1352c07d92629784890f8646a88b3cb0295e0a382fdb3/detection) |
| 0.23.0 Windows EXE inside the ZIP (2026-12-30) | [2 / 70 detections — investigation unresolved](https://www.virustotal.com/gui/file/c971a45d8065bcd3492342c2ead635760f390144d15f3996469dddef8a9766f3/detection) |
| 0.21.0 Android APK (2026-12-26) | [0 / 67 detections](https://www.virustotal.com/gui/file/5d2aaf7ba5fa0af4b4ee1cc82ed066f3d534df1e11c28b327d17cd0adb81d5a2/detection) |
| 0.21.0 Windows EXE inside the ZIP (2026-12-26) | [2 / 70 detections — investigation unresolved](https://www.virustotal.com/gui/file/345fadf86c7dc55fecd7edfc864d98ea9355cdef1198aa9283ea195173c9ddcd/detection) |
| 0.16.0 Android APK (2026-10-21) | [0 / 67 detections](https://www.virustotal.com/gui/file/4fdd3df8fe6780935c63f3bcebd3093cc11476d03a870e861fc6e98f81335b79/detection) |
| 0.16.0 Windows EXE inside the ZIP (2026-10-21) | [2 / 71 detections — investigation unresolved](https://www.virustotal.com/gui/file/4014d703b1c9f5e6ab607319d4f73e281e9c04f7a417a03f0a16d08cc8fa33b0/detection) |

For all four EXE files, Microsoft reported **Trojan:Win32/Wacatac.B!ml**. SecureAge reported **Malicious** for the three older ones and nothing for 0.24.0. A local Microsoft Defender scan of the 0.24.0 files on 2026-12-30 (signatures 1.469.46.0) found no threats, which does not settle the VirusTotal result. Whether these detections are false positives has not been established. Avoid running the Windows binary until investigated.

The 0.24.0 APK report also lists six engines unable to process the file type. The EXE report lists four, and no result from one more. Those outcomes are not clean results. Counts and verdicts can change; the linked reports are authoritative. No result is a guarantee of safety, and results for other versions do not apply to these files.

## Source finding

MainActivity.pcAddress contains a potentially slow regular expression for oversized PC-address input (java/polynomial-redos, high severity in CodeQL). The finding is unresolved. Android device timing, normal-screen reachability and remote exploitation have not been established.

CodeQL no-build analysis does not cover Kotlin or Swift, and Svelte template coverage is not promised. A passing check means the configured operation completed, not that the app is malware-free.

## Download integrity

Release checks verify the published files' sizes, SHA-256 hashes, archive contents and documentation links. They do not execute the app or detect malware. The supplied APK uses its existing development signing certificate; Windows has no commercial code-signing certificate. Preserve ratings when updating: do not uninstall an existing Android app just to force a different-signature update.

| File | SHA-256 |
|---|---|
| Choosen-Android-arm64.apk | 7f5a72f3a2faa43b81aa26b8d35c297113f724110861ff5249bac27f7c2ed19d |
| Choosen-Windows-x64.zip | 5c9e8481c8d54886c50c90f8aed00a3189a9cfd0d5e18cea602dd5cd8f8004d4 |
| Choosen.exe inside the ZIP | e2aa2ae604e78ed845b8dc21a356ff43ad0416c9b4db895542bb760ed7fadc87 |
