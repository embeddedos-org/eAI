# Security

## Reporting vulnerabilities

Follow the root [SECURITY](https://github.com/embeddedos-org/eAI/blob/master/SECURITY.md) policy. At the time of writing it says:

- Report to **security@embeddedos.org**.
- Do not open public issues for vulnerabilities.
- The policy states a response within 48 hours and CVE assignment for confirmed issues.

Provide a clear description, affected versions or commits, reproduction details, impact, and any known mitigation.

Note that the policy's "Supported Versions" table lists `0.1.x`, while the
current project version in `CMakeLists.txt` is 0.2.0. Ask through the
reporting address if you are unsure whether your version is covered.

## Security-relevant limitations

eAI is experimental. In particular, `framework/src/secure_boot.c` is a
development stub that checks boot-chain structure only and does not
cryptographically verify firmware images, and the built-in `http.get` tool
supports plain HTTP only (HTTPS URLs are rejected). See the
[README status table](https://github.com/embeddedos-org/eAI/blob/master/README.md#status).

## Evidence

- Repository: [embeddedos-org/eAI](https://github.com/embeddedos-org/eAI)
- Inspected branch: `master`
- Inspected commit: [`f90c374`](https://github.com/embeddedos-org/eAI/commit/f90c37462fadda3049cdc0fc137168d3c4d56891)
