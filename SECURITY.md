# Security policy

Security fixes target `main` and the newest public stable release. Older
versions receive no guaranteed backports. There is no guaranteed response time.

## Report privately

Use **Security → Report a vulnerability** on the official GitHub repository.
If the button is unavailable, ask the maintainer to enable private reporting
without posting details. Do not disclose a vulnerability in an issue, pull
request, screenshot or public log before a fix is coordinated.

Include affected versions, OS, expected and actual behavior, a minimal safe
reproduction and the impact. Remove account names, device identifiers, paths,
serial numbers and unrelated configuration. Never send signing keys or tokens.

Maintainers should acknowledge privately, assess affected releases, reproduce
in isolation, prepare a fix and regression test, and coordinate disclosure
and upgrade guidance with the reporter.

## Local trust boundaries

DiSwitch reads user settings and controls monitor input through a Windows
DLL or a Linux subprocess. Linux uses a per-user local socket to forward
commands. Use a trusted `PATH`; `DISWITCH_DDCUTIL` overrides the executable
for tests. Keep it unset in normal use. Run without elevation. Avoid sharing
`settings.json`, complete EDID dumps or unredacted `ddcutil detect` output.
