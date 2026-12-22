# hosted_wm_long_page_scroll_stops_at_4000px_2026-12-22

**Status:** OPEN (P2)

A long page in a local hosted window cannot be scrolled to its end: the offset stops at 4000 px.

The compositor shows a scrolled page by painting it from the top down to the bottom of the visible part and copying the visible rows. `_MAX_SCROLL_RENDER_PX` limits the extra height to 4000 px, so everything below 4000 px plus the window height can never be reached. Scrolling also gets slower with the offset, for the same reason.

Code: `compositor/simple_web_window_renderer.spl:695`.

## Reproduction

```html
<div style="height:6000px">top</div><p>end</p>
```
Open it as a local window and scroll down as far as possible. Expected: the last line is visible. Actual (from the source, not yet observed in a running window manager): scrolling stops at 4000 px.

## Notes

Raising the limit only moves the problem and makes the painted surface larger. The fix is to paint only the visible part: `SimpleWebRenderSession.render` already takes a scroll offset. The design is `doc/05_design/ui/hosted_wm_session_owned_page_frame.md` in ormastes/simple.

Shard: `db/hosted_wm_long_page_scroll_stops_at_4000px_2026-12-22.sdn`.

Original record: https://github.com/ormastes/simple/blob/f55cebea905d9d4a98334f5b396757ce57f8f0c1/doc/08_tracking/bug/hosted_wm_long_page_scroll_stops_at_4000px_2026-12-22.md

A fix needs only files of this repository; the renderer already accepts a scroll offset.
