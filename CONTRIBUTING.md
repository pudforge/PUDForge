# Contributing to PUDForge

PUDForge is a map editor for Warcraft II. Reports of problems, ideas and reviews help the most.

## Report a problem or an idea

- **In PUDForge:** Help > Report an Issue, or right-click a control and report on it. PUDForge makes a GitHub issue
  with the version. A crash makes an issue by itself, when you agree to send it.
- **On GitHub:** open an issue with the bug report or the idea template.
- **On Discord:** use `/pudforge-feedback` on the PUDForge Discord server.

Say what you did, what you saw and what you expected. Attach the map if the problem is in a map.

## Try the alpha builds and review changes

PUDForge is developed on the branch `master`. A new version there is a release. A change that is not in a release yet,
and that builds and passes the tests, is an **alpha build** on the
[releases page](https://github.com/pudforge/PUDForge/releases): a pre-release named `v<version>-alpha.<time>`. An alpha
build updates itself to the next one (**Tools ▸ Options ▸ General ▸ Alpha builds**).
[docs/REWRITE.md](docs/REWRITE.md) says what is done and what is not.

As a tester or reviewer:

- Try the newest alpha build with your own maps. Compare it with the released PUDForge: anything that the old one does
  and the new one does not, or does worse, is a bug. Report it as above, with the alpha's name.
- Read the pull requests and their screenshots. Comment on what changes for a user: is it clear, is it faster or
  slower, does it lose something. A review is advice; the maintainer decides and merges.
- Do not send the game's files (maps from the CD, graphics, sounds) in an issue or a pull request.

## Change the code

1. Build: see [README.md](README.md), "Building", and [docs/REWRITE.md](docs/REWRITE.md) for the program's
   layout. Mod project formats have compatibility rules: read [docs/MOD_PROJECTS.md](docs/MOD_PROJECTS.md), 3.4,
   before you change one.
2. Map rules live in `src/PUDForgeCore/`, behind the C ABI. Editing behaviour lives in `src/PUDForgeEditor/`, which
   has no window and so has real tests. The window only shows and asks.
3. Add a test that fails without your change. Run `ctest --test-dir build -C Release -j4`.
4. Check the user interface with a snapshot: `PUDForge --snapshot out.png map.pud`, and `--run <command>` to draw the
   dialog a command opens. Put the pictures in the pull request.
5. Keep each pull request to one change. Say what changes for the user. Texts that a user reads are short and plain
   (ASD-STE100).

By sending a contribution, you agree that it is under the MIT license of this repository (see [LICENSE](LICENSE)).
