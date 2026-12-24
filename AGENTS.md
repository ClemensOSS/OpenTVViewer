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

## AI-assisted commits

- Credit AI contributions in every commit that includes AI-assisted work,
  including documentation, tests and packaging changes.
- Add a `Co-Authored-By` trailer for each contributing AI assistant. For
  OpenAI Codex, use the identity shown below.
- Add one `AI-Model` trailer per distinct model used for that commit. Use
  the exact model ID from the session or tool metadata. If the ID is
  unavailable, say so explicitly. Never guess or substitute a family name.
- Preserve existing attribution when amending, rebasing or squashing commits.
  Add any missing credits for new contributions.
- Omit AI trailers for work authored entirely by humans.

For example, a commit assisted by Codex using `gpt-6.3-astra` ends with
a blank line followed by these trailers.

```text
Co-Authored-By: OpenAI Codex <noreply@openai.com>
AI-Model: gpt-6.3-astra
```
