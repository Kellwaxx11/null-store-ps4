# Sources

PS4 Torrent, GameTorrent, Love Games, BitSearch, The Pirate Bay, Torrents-CSV, BTDigg and BT4G are included. BTDigg and BT4G are DHT search engines: they list what the DHT has seen and know no seeder counts. BitSearch, The Pirate Bay and Torrents-CSV are public torrent indexes: the store reads their PS4 search results and downloads by magnet link. The Pirate Bay has no PS4 category, so its list is short (the "ps4" search in the PlayStation category). Torrents-CSV is an open torrent database: the store reads up to 20 pages of its "ps4" search, and releases with the same name share one card. Their PS4 listings refresh automatically. Use the phone setup to add more sites with their own listing and download rules.

## Installing a source list

**From your phone (easiest).** Open **Options → Catalog source**. The screen shows a QR code
and an address like `http://192.168.1.40:8090/418302`. Scan the code with your phone
camera on the same Wi-Fi, or type the address. Fill in the form, press **Test** to check
the page parses, then **Add source**. The running store picks up the new source automatically.

**From a USB stick.** Create the file on a computer, put it at
`NULL_store/sources.json` on the stick, insert it, and start NULL_store. The app copies it
on first run, when it has no list of its own.

The phone page writes the same file, so both routes mix freely. This file stores your additional sources. Clearing it returns the store to the eight included sources.

## Format

```json
{
  "version": 1,
  "sources": [
    {
      "id": "example",
      "label": "Example Store",
      "base": "http://yazan-minipc.local:8099",
      "listing": "/games/",
      "pageListing": "/games/page/{page}/",
      "maxPages": 20,
      "enabled": true,
      "shape": {
        "item": "article.card",
        "title": ".card-title",
        "size": ".card-size",
        "imageAttributes": ["data-src", "src"],
        "linkClasses": ["download-button"],
        "linkMarkers": [".torrent", "do=download"],
        "blocked": ["data-locked=1"]
      }
    }
  ]
}
```

| Field | Meaning |
|---|---|
| `id` | Short slug. Names the cache file, so keep it stable. |
| `label` | Name shown in the console UI. |
| `base` | Site origin. Use HTTPS, or HTTP for a private IPv4 address or a `.local` hostname. A port is allowed. |
| `listing` | Path of listing page 1, resolved against `base`. |
| `pageListing` | Path template for later pages; `{page}` is replaced. Omit it for single-page sources. |
| `maxPages` | Hard stop, default 20. The scan also stops at the first empty page. |
| `enabled` | Set false to keep the entry but skip it. |
| `shape.item` | Selector for one game card: `tag`, `.class`, `tag.class` or `#id`. |
| `shape.title` | Selector for the title text inside a card. Falls back to the link text, then its `title` attribute. |
| `shape.size` | Selector for a size label. Optional. |
| `shape.imageAttributes` | Attribute names tried in order for artwork. Defaults to `data-src`, `src`. |
| `shape.linkClasses` | Classes that mark a download link on a game page. |
| `shape.linkMarkers` | Substrings that mark a download URL, for example `.torrent`. |
| `shape.blocked` | `attribute=value` pairs that mean gated, paid or delayed. Those links are skipped. |

Selectors are matched against the tag text, so `article.card` means "an `article` element
whose class list contains `card`". Only class and id matching is supported; there are no
descendant or pseudo selectors.

## Rules the app enforces

- Every link must stay on the source's own host, or on `www.` of it. Offsite links are dropped.
- The listing must be plain HTML anchors. Pages rendered by JavaScript are not followed.
- Responses are not decompressed, so a server that ignores `Accept-Encoding: identity`
  cannot be parsed.
- Redirects are followed up to six hops.
- Plain HTTP sources are accepted only for private IPv4 addresses and `.local` hostnames. Use the host computer's LAN name or IP, not `localhost` (that would point back to the PS4).
- A game id is derived from its page URL, so it survives restarts and reordering.
- Downloads need a `.torrent` file or a `magnet:` link with a BitTorrent v1 hash (`xt=urn:btih:`, hex or base32). For a magnet, the store fetches the torrent details from peers (BEP 9) before the transfer starts, so the link needs a reachable tracker or DHT peers.

## Checking a source

Press **Test** on the phone page: it fetches page 1 and reports how many cards matched, so
a wrong selector shows up as `0 games found` before you save anything.

On the console, choose **Settings → Refresh catalogue** and watch the status line. `0 updated / 0 cached / 1 failed` with an empty
library means the page was fetched but no card matched `shape.item`, or the URL did not
match the source host and allowed scheme. A working source reports `1 updated` and fills the grid.

Only add sources you are allowed to use, and respect each site's terms.
