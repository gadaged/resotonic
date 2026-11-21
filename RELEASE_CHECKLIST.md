# Release checklist (Resotonic)

Step-by-step for publishing a new release. Roughly 30 minutes of work.

## 1. Before publishing the repo (first release only)

1. Create the GitHub repository (name: `Resotonic`, short description:
   "Turns any noise into notes in your key — a JUCE resonance/harmony/squash effect").
2. Push `main`: `git remote add origin https://github.com/<you>/Resotonic.git`
   && `git push -u origin main` (do NOT push `experimental` unless you want to).
3. Check GitHub renders README.md (mermaid scheme included) and LICENSE shows
   as "GNU Affero General Public License v3.0".
4. Donation links are intentionally hidden for now (no `.github/FUNDING.yml`,
   no README "Support" section). If/when fundraising goes public, re-add
   `FUNDING.yml` (Boosty / CloudTips — GitHub Sponsors is unavailable for
   RF-resident maintainers) and a README "Support" section.
5. Add topics to the repo page: `juce`, `vst3`, `audio-plugin`, `dsp`,
   `cpp`, `fl-studio`, `chiptune`, `resonator`.
6. Replace `docs/screenshot.png` with a fresh UI capture (current one predates
   HS/AUTO pills and the FOLLOW rename).
7. Record a 30-60 s demo (screen capture + audio) and link it in the README.

## 2. Every release

1. Bump the `VERSION` file (drives the plugin version via CMake).
2. Update `CHANGELOG.md`.
3. Verify: `tests\build_and_run.cmd` (all pass), `tests\preset_check.ps1`,
   full CMake build clean.
4. Commit: `git commit -m "vX.Y.Z: ..."`.
5. Tag: `git tag -a vX.Y.Z -m "..."` && `git push origin main --tags`.
6. GitHub → Releases → "Draft a new release" → pick the tag → paste the
   CHANGELOG section as notes → attach `Resotonic.vst3` (zipped bundle) and
   the Standalone exe → publish.
7. Announcement posts: JUCE forum (Showcase), KVR Audio (DSP and plugin
   development / new releases), r/audioengineering + r/chiptunes — short text,
   one GIF, link to the release, mention AGPL and that AI-assisted development
   is disclosed in the repo.

## 3. After publishing

1. Watch the first Issues (enable them in repo settings).
2. Star history is earned, not bought: the honest path is forum posts +
   the demo GIF + answering questions in the first 48 hours.
