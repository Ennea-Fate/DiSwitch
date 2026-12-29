# Contributing

Issues and pull requests in English or Russian are welcome. Read the
[security policy](SECURITY.md) before posting logs. Use the issue forms for
bugs and monitor compatibility. Discuss changes to settings, input mapping
or hotkey semantics before implementing them on just one platform.

1. Branch from `main`. Keep a pull request focused on one observable change.
2. Follow the surrounding C++17, Rust 2021 or script style. Keep DDC calls
   off the GUI thread. Do not add a fallback that writes after a failed read.
3. Add a regression test with anonymized fixtures. See the [build guide](docs/build.md).
   For input logic, check both directions, a third input, unreadable state,
   missing display and duplicate identifiers. Explain any platform difference.
4. Update docs and the Unreleased changelog. Run `python tools/check.py`,
   `git diff --check` and the applicable platform tests. Include OS, toolchain,
   test results and checks you could not perform in the pull request.
5. Keep generated files out of commits. Use original artwork or document
   permissions, origin and license for any third-party material.

By submitting a contribution, you confirm you have the right to contribute it
under the project's [MIT license](LICENSE).

## Review and conduct

Maintainers triage reports, request reproductions, review changes and decide
what ships. Prioritize unintended writes, privacy and regressions over features.
Include a rationale for closing a report or declining a change.

Discuss the work respectfully. Harassment, threats, disclosure of private
information and discriminatory abuse are prohibited. Report abuse privately
through [GitHub's reporting tools](https://docs.github.com/en/communities/maintaining-your-safety-on-github/reporting-abuse-or-spam).
Maintainers may moderate threads, remove abusive material or restrict access.
