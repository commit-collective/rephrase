# Rephrase

A live-remixing instrument for DJs on the Pioneer DJ DJS-1000, and possibly the TORAIZ SP-16: catch a phrase from
the set, work it out in the headphones, and bring it back or play a variation on the pads. It runs from a USB stick,
started by the SP-16 bootloader, and writes nothing to the unit.

## Where it comes from

- It started as a copy of app-template v2 (github.com/freesp16/app-template), with its history, on the DJS-1000
  support of its pull request #2.
- `upstream` is app-template, and `djs` the fork that carries its DJS-1000 branch until it is merged upstream. The
  history here was rewritten, so they no longer merge: their hardware and platform fixes come in by cherry-pick or
  by diff. Neither is pushed to from here.
- The licence is the template's, AGPL-3.0-only. Code taken from freesp16 (same licence) keeps its notices and is
  credited.
- No Pioneer or AlphaTheta code, firmware or assets go in this repository. Facts about the hardware are fine.
- Before building a piece, check how freesp16 solves the problem and take inspiration from it. Write Rephrase's own
  code, and copy from freesp16 only a small piece that fits exactly, keeping its notices.

## The code

The code stays maintainable, scalable and safe.

- One source of truth for each thing. No constant or table is repeated in another file.
- Clear boundaries between the modules: engine, app, gui and platform.
- The audio thread stays plain and real-time safe: no allocation, no locks, no waiting.
- A new feature is built on the structures already there, not as a special case.
- When a feature would only fit as a special case, propose a refactor to the owner first.
- Run `python tools/quality.py check` before committing. It formats nothing by itself: run `format` first. The
  formatting follows `.clang-format`, and CI fails on any difference.

## The manual

Keep `docs/manual.md` current with each change to how someone uses Rephrase. Cover the controls, what the
player sees or hears, defaults and limits. Keep proposals out of the manual. The README introduces the app
and covers setup and building. Link to the manual for detailed instructions.

## The words

The screen, the manual and the changelog call each thing by one name.

| Word | What it is |
|---|---|
| Take | What a pad holds: the audio, its knobs and its effects |
| Record | Keep the bars that come next |
| Catch | Keep the bars that just played. Never "retro" |
| Past | Bars from further back than the last ones, picked on the input's waveform |
| Snapshot | All the pads as they were when it was stored. RECALL brings it back |
| Session | What PROJECT saves to the stick: the pads, the snapshots and the arrangement |
| Start page | What Rephrase opens on, and SHIFT + HOME brings back |
| LIBRARY | The input that takes from a track on a stick, and the page that picks it |
| MAIN | What the audience hears |
| PHONES | What the DJ hears in the headphones. CUE is the mode that parts it from MAIN |
| Regroove | The page HOT SLICE opens. What each of its pads plays is a variation |
| OFF | A setting or an effect that does nothing now. A place that holds nothing is EMPTY |

A key is called what is printed on it: SAMPLING, HOT SLICE, SCENE.

## The colours

A colour means the same thing on every page. The values are in `resources/design/tokens.json`, under the names in the
second column, and the lamps' in `src/surface/LampRules.h`.

| Colour | Token | What it says |
|---|---|---|
| White | `text` | Content, and the take that is selected. Dimmed (`muted`) for labels and what is off |
| Violet | `accent` | The app's own controls: the focus, a choice made, TRACK, and what a take's effects add |
| Green | `on` | Playing on MAIN, and MAIN's effect |
| Cyan | `cue` | In PHONES: CUE and the input monitor |
| Coral | `danger` | Recording, or about to. Also clipping, DELETE and the first beat of a bar |
| Amber | `warn` | Waiting to come in, paused or held, or worth a look |
| Blue | `sync` | A deck's own sound, and SYNC |
| Orange | `master` | The deck that is MASTER. A loop has an orange of its own, `kLoopRgb`, dim for its beats and bright for the one heard |

- The lamps have fewer colours: red records, green plays, dim blue is a stopped take or a stored snapshot, and white is
  a key that is on or the selected take.
- The rows of Regroove and of the stem page, and the bands of a 3-BAND waveform, have colours of their own.
- A state changes the colour, the fill or the outline, never the shape. Round corners are for what you press, square
  ones for what shows something.
- Text on a bright coral fill is black.

## Writing style

Whatever is written for a person to read (replies, READMEs, docs, changelogs, release notes, code comments and commit
messages) must read naturally, the way a person would say it.

- No semicolons in prose (docs, comments, commit messages and replies). Use a period, a comma, or split the sentence in
  two. Tables, lists of keys and code are not prose and keep whatever syntax they need.
- Prefer short plain sentences over long chains of clauses.
- When editing a text that has semicolons, rewrite them as part of the edit.

## Commits

- Commit completed changes locally. Do not push, tag or release without the owner's approval.
- Commit subjects start with an action verb and stay under 50 characters. A body is optional for a self-explanatory
  change. Otherwise use a blank line and body lines under 72 characters.
- The subject is a plain verb and object: what changed. Each bullet is a short action on one line, one to three of
  them. No reasons, colons or parentheses in a bullet. For example:

  ```
  Align arranger controls and status footer

  - Align edit buttons with the table header
  - Keep paging controls above a full-width status footer
  ```
- No emojis, attribution lines or Co-Authored-By trailers. Do not rewrite published history.

## The changelog

`CHANGELOG.md` tells someone upgrading from the last release what changed for them, not the history of the work.

- The file opens with `# Changelog` and the line "Newest first. A release is a tagged commit."
- What is not released yet goes under `## Not yet released`. A release renames that heading to `## vX.Y.Z`.
- An entry opens with one or two plain sentences: what the release brings, for the person who installs it.
- Its items go under `###` headings: `Compatibility changes` first when there are any, then the repository's own
  areas, then `Fixes` last.
- One short line per item, in plain words for the person who uses it: what changed, not how it was found, why it
  broke or how it was tested. No internal formats or maintainer tooling. A compatibility note may take a second
  sentence.
- A feature new in the coming release is described as it works now. A fix to it, or a change of it, before the
  release amends that feature's line. It never gets a line of its own.
- A fix line is only for a bug that was in a published release.
- A behaviour that changes from the last release goes under `Compatibility changes`.
- Nothing that is not checked yet ("untried", "pending", "experimental") goes in unless the owner wants it said.
