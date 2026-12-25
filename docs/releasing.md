# Releasing

**The push is the publish.** There is no separate release step to run and no
tag to create by hand: CI (`.github/workflows/ci.yml`) reads
`src/PUDForgeEditor/version.h` on every push to `master`, and the first time it
sees a version it has no tag for it builds the editor (`src/PUDForgeApp`) for
Windows, Linux and macOS, runs the whole suite on each, then creates
`v<version>` and a GitHub release with every system's download attached. A
commit that bumps the version ships; a commit that does not just builds.

## What a release carries

| File | What it is |
|---|---|
| `PUDForge-v<version>-windows.zip` | `PUDForge.exe`, `res\` (the icon atlases) and `user-guide.html`. The download for Windows, and what Check for Updates installs (`updates.cpp` looks for the asset whose name ends in `-windows.zip` and checks it against the SHA-256 GitHub measured for it, the asset's `digest`) |
| `PUDForge.exe` | the same program alone, for the update from the retired Win32 client (below) |
| `PUDForge-v<version>-macos.zip` | `PUDForge.app`, one program for Apple silicon and Intel, macOS 11 or later; signed and notarized when the Apple secrets are set |
| `PUDForge-v<version>-x86_64.AppImage` | Linux, x86_64: one file, built on Ubuntu 22.04 with the C++ library linked in, so it runs on glibc 2.35 or newer |
| `PUDForge-v<version>-linux-x86_64.tar.gz` | the same program as a folder: `PUDForge`, `res/`, the user guide, `icons/` |

Each is built by its own job (`windows`, `linux`, `macos`), and the `release`
job runs only when all three passed, so a release is never missing a system.
The release is built with `-DPF_PUBLIC_BUILD=ON`: the tools that wait for a
review are left out. The packaging is in scripts a person can run too:
`packaging/linux/appimage.sh` and `packaging/macos/mac_dist.sh`. The alpha
workflow (`alpha.yml`, on `master` commits that are not released yet) runs the same two scripts, so a
script that broke can show up in an alpha before a release depends on it.

## The update from the Win32 client

Released Win32 clients (0.1.80 and older) check `releases/latest` and accept
exactly one asset: the one named `PUDForge.exe`. They download it, check it
against the **first** SHA-256 in the release notes, put it in place of their
own exe and restart. They know nothing of a zip. So every release also carries
`PUDForge.exe` on its own, and the notes list its hash first:

1. The Win32 client offers the update as it always has, and puts the new
   `PUDForge.exe` in its place. That much is the whole of what it can do: the
   icon atlases (`res\`) and the user guide are not there.
2. The new program starts, finds no atlas in `res\` beside it, and asks
   (`completeInstall`, `updates.cpp`): Finish the Update. It reads this
   version's release from the API, downloads the Windows zip, checks it
   against GitHub's SHA-256, puts the files in place (with the permission
   prompt when the folder needs it, as every update) and restarts. Its
   settings came over by themselves (`importWin32Settings`).
3. From then on it is the new program, and Check for Updates installs the zip.

Asked rather than done silently because it is a download nobody clicked for;
"Not Now" leaves a program that runs without its icons and asks again at the
next start. This keeps one program and one update path rather than a last
Win32 build whose only job is to install another one: a bridge exe would be a
second program to build, sign and keep working on a branch where the Win32
client no longer builds by default.

Keep `PUDForge.exe` in the releases while anyone may still be on 0.1.80 or
older: the download counts on the releases page say when that has stopped.
Two things would break the path and are checked in CI: a release without
`PUDForge.exe` (the release job refuses to publish one), and a changelog
section that says "SHA-256" (a warning: the old client would read that hash
first and refuse the download as damaged).

That is why everything worth checking has to be checked before the push, and
why `scripts/prep-release.ps1` stops without touching GitHub.

## The short version

```powershell
powershell -File scripts/prep-release.ps1            # patch bump, changelog, build, tests
# read CHANGELOG.md and rewrite the new section
git add -A
git commit
git push origin master
gh run watch --repo pudforge/PUDForge
```

## What the script does

`scripts/prep-release.ps1 [-Part patch|minor|major] [-NoBump] [-SkipTests]
[-AllowDirty]`

1. Refuses to run off `master`, or on a dirty tree unless `-AllowDirty` (which
   is the usual case: the release commit and the changes it ships are normally
   written together).
2. Bumps `version.h` — one place, which feeds the title bar, About,
   `--version` and the `VERSIONINFO` block Explorer reads. It refuses a version
   that origin already has a tag for.
3. Opens a `## <version>` section in `CHANGELOG.md` if there is not one,
   seeded as HTML comments with every commit subject since the last tag.
4. Configures, builds the editor, checks that the exe's `VERSIONINFO` carries
   the new version — a stale unrelinked exe is a release without the change in
   it — and runs `ctest`. It builds Windows only; Linux and macOS are proved by
   CI (the `test` jobs on every pull request).
5. Prints what is left. It never pushes, tags, or calls `gh`.

`-NoBump` checks the version that is already in `version.h` instead of moving
it. Use it for the last look before a push when the release was prepared over
several commits: `version.h` asks for a bump on every commit, so by then the
number is already the one that will ship.

## The changelog is the release notes

CI posts the `## <version>` section of `CHANGELOG.md` verbatim as the release
body, followed by the standing text about what the download is and that the
game is required. So the section is written for whoever lands on the releases
page, not for whoever wrote the commit — the seeded commit subjects are a
reminder of what happened, not the notes.

**Write the section in ASD-STE100** (Simplified Technical English), as a short
list of what is different for a user — one bullet per change, under **Fixed**,
**New** or **Changed**: one idea per sentence, 25 words at
most, active voice, present tense, the same word for the same thing every time,
and no metaphors or jargon. "Feature X now supports Y", or "a problem that
caused Z is corrected" — not the reasoning behind the change, which belongs in
the commit message and the code, and not the conditions and defaults, which
belong in the user guide. `CHANGELOG.md` repeats these rules at the top,
where whoever is editing it will see them.

A section is keyed to a *release*, not to a commit. `version.h` is bumped on
every commit, but only the version sitting on `master` when CI runs gets a tag,
so several patch bumps can fold into one released version. The section covers
everything since the previous tag.

If a version has no section, the release still goes out with the standing text
alone. That is deliberate: a release held back over a missing heading helps
nobody.

## Checking a release afterwards

```powershell
gh run list    --repo pudforge/PUDForge --limit 3
gh release view v0.1.28 --repo pudforge/PUDForge
```

The Windows program is statically linked (`/MT`): there is no Visual C++
redistributable to install. It needs the `res\` folder beside it, which is why
the zip and not the exe is the download. The checks a release deserves:

```powershell
gh release download v<version> --repo pudforge/PUDForge --dir check
Get-FileHash check/* -Algorithm SHA256   # against the notes
```

On a Mac, `spctl --assess --type execute --verbose PUDForge.app` says
`accepted` and `source=Notarized Developer ID` for a notarized app; on Linux,
`chmod +x` the AppImage and run it with `--version`.

## Signing

`PUDForge.exe` is signed by [SignPath Foundation](https://signpath.org), which
gives open source projects free code signing. The padlock is not the point.
Windows attaches reputation to the *signer*, and that outlives any single
build, so every signed release inherits what the ones before it earned.
Unsigned, each release is a hash the world has never seen, carrying no
publisher name, and browsers and scanners answer that by guessing. That is why
people were told the download was a virus.

### What was measured

The story below was the working theory. It was tested on 2 September 2026
with `scripts/vt-check.ps1` and the `Scan experiment` workflow, and it is
wrong. What VirusTotal's 71 engines said:

| Build | What it carries | Verdict |
|---|---|---|
| v0.1.65 | no network code | clean |
| v0.1.67 | Report an Issue: WINHTTP, a POST to workers.dev | clean |
| v0.1.69 to v0.1.73 | report removed; updater from 0.1.71 | Microsoft only, `Trojan:Win32/Wacatac.B!ml` |
| 0.1.72 built on a desktop, MSVC 14.41 | same source | clean |
| 22 runner builds of one source: MSVC 14.29, 14.41, 14.44, /O1, /O2, LTCG, GCC | same source | 18 flagged by Microsoft only, 4 clean |

Two runner builds differing in nothing but their four timestamp bytes went
different ways, and a file's verdict is stable on rescan. So the verdict is a
deterministic score sitting on a threshold, from Microsoft's static
machine-learning engine alone; no other engine ever agreed, and the desktop's
Defender with cloud lookups says both flagged and clean files are fine. No
toolset, flag or feature of the program moves it. What moves it is a
signature, which is what SignPath is for, and a false-positive report to
Microsoft, which retrains the model on this program.

Two things were thought to make it worse than the average unsigned binary,
and neither turned out to matter:

- **The exe now phones home.** v0.1.66 is the first build that imports
  `WINHTTP.dll` at all — ten new imports, every one of them network. Before it
  the program made no outbound connection of any kind. Check for Updates
  (0.1.71) keeps the import for good: it reads the releases API and downloads
  the exe from the release, which is a GET to `api.github.com` and
  `github.com` and nothing else. A downloader that replaces its own exe is a
  shape scanners weigh too, and the checks above are what a report should be
  read against.
- **What sits beside those imports reads badly.** v0.1.66 adds forty strings to
  v0.1.65, and `pudforge-feedback.pudforge.workers.dev`, `/report`,
  `Content-Type: application/json` and `,"log":` are all among them. To a
  classifier that is an unsigned executable carrying a hardcoded host, a JSON
  POST and a field called `log` — the feature vector of an infostealer — and
  `*.workers.dev` is a namespace heavily abused for command and control. A
  custom domain in front of the worker costs nothing and removes the worst of
  it.

  **Do not answer this by splitting or encoding the string.** Hiding a hostname
  from a scanner is what malware does, and string obfuscation is itself
  something scanners weigh. It would make the score worse, not better.

### How the workflow does it

CI never hands the binary to SignPath. It uploads `PUDForge.exe` as a workflow
artifact, and SignPath reads it back out of the run through GitHub's own API,
so what gets signed is provably what that run built rather than whatever the
holder of the API token felt like uploading. The signed file comes back to
`signed/`, and that is what goes into the Windows zip and beside it as
`PUDForge.exe` — the hashes in the release notes are taken after signing,
because signing rewrites the file. The artifact SignPath reads is unchanged by
the move to the SDL3 editor: still one `PUDForge.exe` in the artifact's zip.

**Signing is skipped, not failed, when it is not configured.** The API token is
the one part that cannot live in the repository, so its absence is exactly what
"not set up yet" looks like, and holding a release back over it would help
nobody. The run says `NOT SIGNED` in the log and the release notes carry the hash
alone, without the signer. If a release goes out unsigned when it
should not have, that line in the log is where it says so — an expired token
looks the same as an unconfigured one.

### Setting it up

1. **Apply** at <https://signpath.org/apply>. The project qualifies: MIT
   licensed, public repository, built entirely by GitHub-hosted runners.
   Approval takes days rather than minutes and is done by a person.
2. **In SignPath**, once the organization exists: add the predefined
   `GitHub.com` trusted build system, create a project for this repository and
   link the build system to it.
3. **The artifact configuration** has to match what `upload-artifact` produces.
   It uploads a ZIP, so the root element must be `<zip-file>` containing the
   `<pe-file>` for `PUDForge.exe`. This is the step that usually goes wrong
   first, and it fails with a message about the artifact not matching the
   configuration.
4. **In this repository**, add one secret and three variables. All four go
   together; the workflow checks for the token and the organization id and
   skips signing unless both are present.

   | | |
   |---|---|
   | secret `SIGNPATH_API_TOKEN` | an API token for a SignPath user with submitter rights |
   | variable `SIGNPATH_ORGANIZATION_ID` | the organization GUID |
   | variable `SIGNPATH_PROJECT_SLUG` | the project slug |
   | variable `SIGNPATH_SIGNING_POLICY_SLUG` | `test-signing` while proving it out, `release-signing` after |

   ```powershell
   gh secret set SIGNPATH_API_TOKEN --repo pudforge/PUDForge
   gh variable set SIGNPATH_ORGANIZATION_ID --repo pudforge/PUDForge --body '<guid>'
   gh variable set SIGNPATH_PROJECT_SLUG --repo pudforge/PUDForge --body '<slug>'
   gh variable set SIGNPATH_SIGNING_POLICY_SLUG --repo pudforge/PUDForge --body 'release-signing'
   ```

5. **Check the first signed release** rather than assuming it. The run log
   should say `signed:` and not `NOT SIGNED`:

   ```powershell
   gh release download v<version> --pattern PUDForge.exe --output signed.exe
   Get-AuthenticodeSignature signed.exe | Format-List Status, SignerCertificate
   ```

   `Status` is `Valid` and the certificate names the project. Anything else and
   the release went out unsigned.

Reputation is not instant with the OV certificate SignPath Foundation issues —
it accrues over weeks of downloads. Releasing less often helps it along: a hash
that stays current for a fortnight collects some, and one replaced the same
afternoon collects none. Twelve releases in three days is what the last week
looked like, and it is the other half of why nothing was ever trusted.

Until reputation builds, a false positive is still worth reporting to whoever
made it. Microsoft's form is <https://www.microsoft.com/en-us/wdsi/filesubmission>
and usually answers within a few days. It clears one hash, so it is worth doing
for a release people are actually downloading and not for every patch bump.

## Signing for macOS

`packaging/macos/mac_dist.sh` signs the app with a Developer ID, the hardened
runtime and a timestamp, sends the zip to Apple's notary service, staples the
ticket to the app and zips it again. Without the secrets it signs ad hoc and
says `Signing skipped` and `Notarization skipped` in the log; the release notes
then tell Mac users to open the app the first time with right-click, Open. As
with SignPath, the absence of a secret is what "not set up yet" looks like, and
it does not hold a release back.

It needs an Apple Developer Program membership (paid, per year). Then, as
repository secrets (all five; the script checks for the first two and then the
last three):

| Secret | What it is |
|---|---|
| `APPLE_CERT_P12` | the "Developer ID Application" certificate with its private key, exported from Keychain Access as a .p12 and base64-encoded (`base64 -i cert.p12 \| pbcopy`) |
| `APPLE_CERT_PASSWORD` | the password the .p12 was exported with |
| `APPLE_ID` | the Apple ID of the developer account |
| `APPLE_TEAM_ID` | the team id (ten characters, Membership details) |
| `APPLE_APP_PASSWORD` | an app-specific password for that Apple ID (appleid.apple.com, Sign-In and Security) |

```powershell
gh secret set APPLE_CERT_P12 --repo pudforge/PUDForge < cert.p12.base64
gh secret set APPLE_CERT_PASSWORD --repo pudforge/PUDForge
gh secret set APPLE_ID --repo pudforge/PUDForge
gh secret set APPLE_TEAM_ID --repo pudforge/PUDForge
gh secret set APPLE_APP_PASSWORD --repo pudforge/PUDForge
```

The run log of the `macos` job says `Signing with: Developer ID Application:
...` and `Notarized:` when it worked. A local build can be signed with a
certificate of the user's own keychain: `MAC_SIGN_IDENTITY="<name>" bash
packaging/macos/mac_dist.sh build/PUDForge.app out.zip`.

## Linux

The AppImage needs no secret. `appimagetool` is downloaded by the script from
its `continuous` release on each run, so a broken upstream build shows up as a
failed `linux` job; pass the tool's path as the third argument to pin one.
The app id is `io.github.pudforge.PUDForge` everywhere: the `.desktop` file's
name, the icons, the MIME package, Wayland's app id and X11's window class (SDL
takes it from `SDL_SetAppMetadata`) and the macOS bundle id.

## If something goes wrong

- **CI went red after the push.** Nothing was released: the release job runs
  only after every system's build and tests passed. Fix, bump the patch again,
  push again.
- **Released with wrong notes.** `gh release edit v<version> --notes-file -`
  fixes the release; fix `CHANGELOG.md` in the next commit too, since that is
  the source.
- **Released by mistake.** `gh release delete v<version> --cleanup-tag`. Then
  bump past that version rather than reusing it, so nobody is left holding a
  binary that claims a version number that now means something else.
- **The version was bumped but nothing shipped.** CI only releases from
  `master` on a `push` event, and only when the version has no tag. Check that
  the push landed on `master` and that `git ls-remote --tags origin` does not
  already have it.
