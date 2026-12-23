# OpenTVViewer Project Instructions

## Shared application code

- Implement behavior and UI shared by the viewer and inspector in common components. Update both applications together when a shared concern changes.

## Editable windows

- Stage user changes in settings and editor windows until an explicit Apply
  button is pressed.
- Provide a Restore button whenever staged changes can be returned to the last
  applied state, and disable Apply and Restore when nothing is pending.
- Warn before closing a window with pending changes, allowing the user to
  discard them or cancel the close.
