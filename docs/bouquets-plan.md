# Bouquets plan

Status: implemented 2026-11-18 on `fix/gpu-playback-timeshift-stability`;
changed the same day so that Favourites and bouquets are independent lists
(see "Revision" below).
Not done yet: the scroll arrows at the ends of the tab bar (the bar scrolls
with the mouse wheel and by dragging).

## Goals

1. Split favourites into **bouquets**: named, ordered channel lists, such as
   "German", "Sky" or "Radio". A channel may be in several bouquets.
2. Keep one **favourites list** that decides channel numbers: all bouquets in
   bouquet order, each channel once, at its first place.
3. Switch between lists in the channel pane with the buttons at its bottom,
   which today are "★ Favourites" and "All Channels".
4. Show bouquets as submenus in the Favourites menu.
5. Leave room for later sources: imported Enigma2 channels arrive in a
   bouquet of their own, and Enigma2 `userbouquet.*.tv` files can become
   bouquets.

## Concepts, as the user sees them

| Name in the UI | What it is |
|---|---|
| **Bouquet** | A named list of channels in an order the user chooses, with an optional icon. |
| **Favourites** | All bouquets one after another, each channel once. It numbers the channels (1, 2, 3, … or from 0). |
| **All channels** | Every channel in the channel list, unchanged. |

With only one bouquet, Favourites and that bouquet are the same list. The pane
then shows only "★ Favourites" and "All channels", exactly as today, so
nothing changes for users who don't create a second bouquet.

## Channel pane

The bottom bar becomes a row of tabs:

```
[ ★ ] [ 1 ] [ 2 ] [ 🇩🇪 ] [ Sky ] … [ All ]
```

- Far left: **★ Favourites**, which can be hidden in settings.
- In between: one tab per bouquet, in bouquet order. A tab shows the bouquet's
  icon if it has one, otherwise its position (1, 2, …). The tooltip and the
  pane title show the bouquet name.
- Far right: **All channels**, which can be hidden in settings.
- With many bouquets, the row scrolls sideways with the mouse wheel and
  shows small arrows at the edges; the selected tab stays in view.
- Every list shows each channel's Favourites number, so number keys work the
  same whichever tab is open. All channels shows the number only for
  channels in a bouquet.
- Right-clicking a channel offers **Add to bouquet ▸** (a check item per
  bouquet) and **Remove from this bouquet**. The changes are staged in the
  Bouquet Editor's draft, which opens so the user can apply them.

## Favourites menu

- One bouquet: a flat channel list, as today.
- Several bouquets: a submenu per bouquet, in bouquet order, with icon and
  name. The Favourites list comes first as "★ All favourites" when that tab
  is enabled.

## Number keys and + / −

- Number keys always pick from the Favourites numbering.
- + and − step through the list of the tab that is open in the pane (or the
  Favourites list when the pane is closed or shows All channels). Wrapping at
  the ends follows the existing loop setting.

## Bouquet Editor (replaces the Favourites Editor)

A master–detail window, staged until Apply like today:

- **Left: bouquets.** Add, rename (inline), delete (with confirmation if not
  empty), move up and down, and choose or remove an icon (PNG or SVG, shown
  at tab size; copied into the data folder, so the original file may move).
- **Right: channels of the selected bouquet.** Reorder (drag or buttons),
  remove, and **Add channels…**, which opens a searchable channel picker with
  check boxes. A channel already in the bouquet is shown checked.
- A note under the list says which channels this bouquet adds to the
  Favourites numbering, and which already appear earlier.

The Channel Editor's star stays. With one bouquet it toggles the channel in
it. With several it opens a small menu of check items, one per bouquet. The
column is checked when the channel is in any bouquet.

## Settings

The "Channel list" page (under User interface) becomes **Channel pane** and
collects what is now spread over three pages:

| Setting | Values | Replaces |
|---|---|---|
| Show the channel pane | on / off | "Right-side channel pane: Hidden" (Interface page) and the View menu entry |
| Tabs | ☑ Favourites first · ☑ All channels last | new |
| Open with | Last used tab · Favourites · first bouquet · All channels | "Right-side channel pane: Favourites / All channels" |
| Search field in favourites and bouquets | Always · Button on the scroll bar · Off | "Favourites search" (same values) |
| Channel numbers | Start at 1 · Start at 0 | "Channel numbering" (On-screen display page) |
| At the end of the list, + / − | wrap around · stop | "Loop through favourites" (On-screen display page) |

If both the Favourites and All channels tabs are off, the bouquets remain;
the page prevents hiding the last remaining tab. Existing stored values are
migrated to the new keys.

## Storage

`favourites.json` goes to format version 3:

```json
{
  "formatVersion": 3,
  "bouquets": [
    {"id": "b1", "name": "Favourites", "icon": "", "channels": ["12582912:1019:1:10301", "…"]}
  ],
  "channels": [ {"channelId": "…", "name": "…", "…": "…"} ]
}
```

- `channels` keeps one snapshot per channel in any bouquet, so a bouquet
  survives channels that leave the list, as favourites do today.
- Version 2 files load as one bouquet named "Favourites", in their order.
- Icons live in `<data>/bouquet-icons/<id>.png` (scaled to at most 96 px high)
  or `.svg`.
- A channel search that replaces channel identities relinks them in every
  bouquet, as it does for favourites today.

## Code

- `ChannelCatalog`: bouquets instead of one favourites list; the Favourites
  list is derived. `FavouritesEditor` becomes `BouquetEditor` with staged
  bouquets (add, rename, delete, move, icon, channel order, membership).
- `AppController` / `ViewerSession`: a list model per pane tab, the menu
  entries per bouquet, numbering and stepping from the derived list.
- QML: tab bar in `ViewerFavouritesPane`, submenus in `ViewerFavouritesMenu`,
  `BouquetEditorWindow`, the Channel Editor star menu, and the new settings
  page. Shared by the viewer and the inspector where they use these parts.
- Translations for all new strings in the four languages.

## Tests

- Derived Favourites order: duplicates across bouquets, empty bouquets,
  channels missing from the list.
- Version 2 migration, version 3 round trip, relinking.
- Editor staging: every operation, Restore, Apply, the close guard.
- Pane: tab visibility rules (one bouquet, tabs hidden), numbering in each
  tab, + / − within a tab.

## Revision: independent Favourites (2026-11-18)

Deriving Favourites from all bouquets was confusing in use: the migrated
favourites became bouquet 1, and removing channels from it removed them from
Favourites. Now:

- **Favourites** is one list of its own. The star in Channel Editor edits it,
  and it numbers the channels.
- **Bouquets** are independent lists; adding a channel to a bouquet does not
  make it a favourite, and removing a favourite leaves its bouquets alone.
  There may be no bouquets at all.
- The pane shows ★ Favourites (always, without bouquets), the bouquets
  numbered from 1, and All channels. Bouquet channels that are favourites
  show their favourite number.
- The Bouquet Editor lists ★ Favourites first (no rename, icon, move or
  removal) and the bouquets after it. Add Channels opens on Favourites for a
  bouquet, with a switch to all channels; for Favourites it shows all
  channels.
- `favourites.json` format 4 stores `favourites` and `bouquets` separately.
  In format 3, the bouquet with id `favourites` becomes the favourites list
  and the others stay bouquets.

## Later

- Import Enigma2 `bouquets.tv` / `userbouquet.*.tv` files as bouquets.
- Enigma2 receivers' channels (OpenWebif) in a bouquet of their own; see
  `docs/tuner-configuration-plan.md`.
- Radio bouquets shown only when a radio channel plays, if that proves useful.
