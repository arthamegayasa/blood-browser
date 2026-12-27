# 1. Use Blood for browser policy and CEF for the web platform

Accepted 2026-12-27

## Decision

Build a Windows x64 application with a native Win32 interface. Compile the [Blood package](../../core/package.blood) to a DLL with a generated C header. Keep address resolution, search ranking, workspace traversal, tab scheduling, resource policies and permission eligibility in Blood. The C++ host handles windows, OS integration, the tab lifecycle and CEF callbacks. SQLite from Windows stores the local session, bookmarks, history and preferences.

Use the [Chromium Embedded Framework](https://github.com/chromiumembedded/cef) for navigation, TLS, rendering, media and JavaScript. Pin the Windows CEF binary distribution and load it using its [sandbox bootstrap](https://chromiumembedded.github.io/cef/sandbox_setup). Require the matching sandbox compatibility hash for every process. Reject remote debugging and arbitrary engine flags at the normal browser entry point.

## Reasons

A bundled engine makes Chromium updates, command-line defaults and reproducible testing explicit. It also adds a large runtime and makes this project responsible for engine updates. A system WebView would simplify distribution at the cost of engine control. A new HTML, JavaScript and networking stack would delay daily website compatibility and introduce substantial security work.

[Blood](https://github.com/anomalyco/blood) is pre-alpha. The pinned compiler builds an isolated policy library without filesystem or network capabilities. A small native ABI keeps the host testable while the language evolves. Ownership and buffer bounds still need explicit testing at that boundary.

## Consequences

- Compile against the headers that match the pinned runtime. On upgrades, check the API version, CEF bootstrap digest and resources, licenses, archive allowlist and sandbox behavior. Build with a fresh wrapper cache.
- Never replace a failed sandbox launch with an unsandboxed browser. Keep cross-site isolation enabled. The soft renderer limit can be exceeded when Chromium requires a separate process.
- Ship source and build scripts in the repository. Locally built ZIP files contain only expected runtime files, including dependency licenses and Chromium credits. Signing and automatic updates require a separate distribution decision.
- A direct integration check exercises the DLL exports. The desktop tests launch the actual program with isolated local profiles and no remote debugging port.
