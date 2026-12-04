# 0062. Publish the packages main built

- Status: Accepted
- Date: 2026-12-04

## Context

One workflow (`release.yml`) built, tested and packaged on every pull request, push to `main` and `v*` tag. CI
skipped the release PR and its merge, so the tag built the release from scratch: 13–16 minutes after tagging,
and the published files were not the ones any earlier run had tested. Pull requests paid for packaging and the
install checks (about 5 of Windows' 12 minutes) even when they changed nothing those steps check.

## Decision

- `release.yml` ("Build and package") no longer runs on tags. Pull requests build and test; a `changes` job turns
  on packaging and the install checks for those that touch workflows, packaging, scripts, CMake, notices or the
  install, update, hook and IPC code. Pushes to `main` and manual runs always package and keep the packages as
  artifacts. The merge of a release PR is built like any other main push.
- Each main commit builds in its own concurrency group and is never cancelled, so the commit a release tags has
  its packages. Pull request runs are still cancelled when superseded.
- `publish.yml` runs on `v*` tags. It finds the successful main push run of the tagged commit (waiting for one
  still running), downloads its packages and component blobs unchanged, and then does what the tag build did:
  publishes shared components, adds the source and Qt source archives, writes the download table (which fails
  unless every asset carries the tag's version) and drafts the release. It reads `QT_VERSION` from
  `release.yml`, so the version stays in one place.
- `publish.sh` waits for main's build of the version bump and pushes the tag only when it passed.

## Consequences

The release step takes a minute or two and publishes the bytes CI tested; a failed publish can be re-run without
rebuilding. The whole release still takes about as long, because the version bump must be built on main (the
version is compiled in). A pull request that breaks packaging without touching a listed path is caught on main
instead; a manual run on its branch packages it first. Artifacts must outlive the gap between merge and tag
(90 days by default), which `publish.sh` keeps to minutes.

## Validation

### Pull request checks — 2026-12-04

The pull request that adds this touches `.github/workflows/`, so its checks package and run the install checks on
all three platforms with the new conditions.
