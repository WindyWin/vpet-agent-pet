# Pack sources

Open **Settings → Pet** (or **Plugins**) → **Browse pack sources…**. The official
[gallery](https://github.com/WindyWin/agent-pet-gallery) is configured by default.
Choose **Refresh** to load its current release catalog, then select a pack for its
preview, author, licence, compatibility, and any integration setup notes. Visible
rows load thumbnails without downloading the pack. Valid PNG previews are cached
under `<data>/sources/previews/` for offline browsing; selecting a row shows its
larger preview. Importing a local archive also shows its preview before accepting terms.

**Install…** or **Update…** downloads the selected version. The app checks its exact
byte count and SHA-256, validates the archive using the local import pipeline, and
checks its identity and metadata against the catalog. Review the complete terms
and choose **Accept terms and install**. Agent Pet then offers to use a new pet or turn on a
new plugin (restarting once to show it), or to restart for an update of a pack in use; the
change otherwise applies at the next start. An installed version is preserved if download, validation or consent fails.
**Cancel download** or closing the browser discards the temporary download.

**Remove pack…** queues removal for the next start. Removing the selected pet
switches to VPet; removing a plugin clears its enabled preference. Newly installed
plugins are not enabled automatically. Enable them separately in Settings, and
follow setup notes for any external extension or bridge: installing data does not
connect an integration.

## Third-party sources and direct links

Use **Add source…** with an HTTPS catalog URL. The warning explains that the source
operator controls its contents and updates. Third-party sources are labelled in
the source selector. A checksum proves agreement with that catalog, not authorship
or redistribution permission. Metadata, descriptions and setup notes are plain text.
Manual installations and changes of source require consent. Automatic updates
require separate per-source permission and unchanged terms (see below).

**Install from URL…** accepts an HTTPS `.agentpet` link without a catalog. It warns
that this download has no expected digest. The archive limits, compatibility checks
and full terms confirmation still apply. Local file imports remain available.

**Remove source** removes a third-party source from the list; it never uninstalls
its packs. The built-in official source cannot be removed. Background checks only
contact sources of installed packs when automatic checks are enabled (see below). Selecting a pack fetches its PNG preview. Browsing a cached catalog
works offline; previews may be unavailable. A failed refresh retains the last
valid catalog. Packs missing from a newer catalog remain installed and can still be
removed in Settings under **Pack maintenance → Remove installed pack…**.

Configuration and catalog caches live under `<data>/sources/`, in the same per-user
application data location as local packs. A read-only or package-managed application
install does not prevent installing packs. The browser offers manual updates and
per-source automatic updates; see “Updates for installed packs”.

## Publishing a source

Host an HTTPS `index.json` matching the example below. Use `schema_version: 1` and
one entry per `(kind, id)`. Publish immutable, versioned `.agentpet` archives and
PNG previews, then update the index. No app release is needed: users choose Refresh.
The official index is the gallery's latest release asset:
`https://github.com/WindyWin/agent-pet-gallery/releases/latest/download/index.json`.

```json
{
  "schema_version": 1,
  "packs": [{
    "kind": "pet",
    "id": "example-cat",
    "version": "1.0.0",
    "name": "Example Cat",
    "description": "A small companion.",
    "author": "Example artist",
    "license": "CC0-1.0",
    "schema": 2,
    "minAppVersion": "0.17.0",
    "preview": "https://example.org/releases/1.0.0/cat.png",
    "download": "https://example.org/releases/1.0.0/cat.agentpet",
    "bytes": 12345,
    "sha256": "replace-with-the-64-lowercase-hexadecimal-sha256-digest"
  }]
}
```

The size/digest above are placeholders. Use the exact archive byte count and SHA-256.
`minAppVersion` must name an app release that actually supports the pack's features;
the example is syntax, not a compatibility claim. Identity, version, author, name,
licence, schema, minimum version and plugin target must agree with `pack.json`.

Plugin entries use `kind: "plugin"` and require `pet`, the target pet id. Optional
`setup` text (up to 4096 characters) explains external dependencies. A missing target
pet disables installation until that pet is installed and the application restarted.
No field executes code, enables plugins, or registers external hooks.

Indexes are capped at 2 MiB and 1000 entries. Unknown fields, duplicate identities,
invalid versions, non-HTTPS URLs, credentials, URL fragments and missing digests are
rejected without replacing the cache. Description and setup text are capped at 4096
characters; names/licences at 64 and authors at 128. Source URLs are at most 2048
characters, and at most 32 sources including the official source may be configured.
Previews must be PNG, at most 4 MiB and 512 × 512 pixels. Archive downloads are capped
at 544 MiB; the importer enforces the stricter per-kind extracted-data limits.
HTTPS redirects are allowed up to five hops; credentials and insecure redirects are
rejected. Idle requests time out after 30 seconds, with a ten-minute transfer limit.

## Updates for installed packs

Source installs now record the catalog URL, version, archive SHA-256 and accepted
terms in app-owned storage outside the pack. Local imports and direct URL installs
have **no source** and are never automatically updated. Existing installations
from older app versions also have no source; explicitly installing a newer version
from a catalog establishes its origin after you accept its terms.

When **Check automatically once a day** is enabled in Updates settings, Agent Pet
checks the sources of installed packs shortly after startup when due, then daily.
The last attempt is saved across restarts. Disabling that setting stops background
pack checks and downloads too. App-binary download/install modes do not grant
permission to update packs. Explicit catalog refresh and manual installation remain
available. Offline or failed checks retain the last valid catalog and working packs.

In **Browse pack sources**, select a source and enable **Automatically update
installed packs from this source** to opt in. This is off by default for every
source, including the official gallery. Only newer versions of packs already
installed from that exact source qualify. Downloads run sequentially with size,
SHA-256, archive and compatibility validation; progress and cancellation are shown
in the browser. Verified updates are staged and apply on the next start, preserving
selected pets and enabled plugins. A failed or cancelled download leaves the
working version intact. Interrupted staging and origin commits recover at startup.

Changed author, licence or full displayed terms require manual acceptance. Such an
update is available in the catalog but is not automatically staged. A version that
requires a newer app or unsupported schema is also visible, with its compatibility
reason, and is not downloaded automatically. A pack disappearing from a catalog
never removes it.

Removing a source keeps its installed packs and permanently revokes their origin
and that source's automatic-update consent. They appear as **No source (manual
updates only)**. Staged automatic changes from the removed source are discarded
on the next start. Re-adding the same URL does not restore previous consent or
origins; install a newer catalog version explicitly to establish the origin again.
Disabling automatic pack updates stops further background downloads; updates that
were already verified and staged remain pending for the next start.
