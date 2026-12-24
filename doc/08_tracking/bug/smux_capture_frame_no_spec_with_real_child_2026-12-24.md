# smux: no spec asserts a composited frame with a real child's output

Status: OPEN (P3), 2026-12-24. Found when the cases of the deleted
`mux_model.spl` moved to `test/01_unit/os/apps/smux/smux_window_panes_spec.spl`.

`smux_capture_frame` (apps/smux/api.spl) drains every pane and composites one
frame. No spec calls it. The moved composite case takes the places from the
service (`smux_window_rects`, before and after a zoom) and puts the pane
content in by hand through `smux_composite_cells`, because no child process
runs in that spec. `smux_api_spec.spl` does start a shell on a PTY and asserts
its output, but for one pane and through `smux_capture`, not through a frame.

Missing: two panes, each with a shell on a PTY printing its own word;
`smux_capture_frame` shows both; after `smux_toggle_zoom` it shows only the
zoomed pane's word. Only on hosts with a PTY.

Also dropped with the model and not carried over: the `*` mark of the active
pane in the model's own frame text; the service's frame has no such mark.
