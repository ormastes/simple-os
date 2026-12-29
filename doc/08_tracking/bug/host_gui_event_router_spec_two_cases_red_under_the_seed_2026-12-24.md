# host_gui_event_router_spec: two cases red under the seed runner

Status: FIXED 2026-12-29. The red cases came from the spec: `find_widget`
returns `WidgetNode?` and the two cases called `get_prop` on the Option. With
`unwrap()` they run. The second case also expected a key press to insert its
character; the key and its text come as two events and only the text inserts
(`handle_normal_key` in the library's `common/ui/event.spl`), so it now checks
both. The wrong position in the message (line 662 of a 214 line file) is a
defect of the seed and stays open there. The text below is the first report.

`test/01_unit/os/compositor/host_gui_event_router_spec.spl`: 5 cases, 3 pass.
Red on main 9ed0831f and on 6950a506, with the same text for both cases
("captures pointer and commits text without an event aggregate", "delivers
keys and committed text only to the focused GUI window"):

    semantic: .../host_gui_event_router_spec.spl:662:21: method 'get_prop' not
    found on value of type enum in nested call context

The spec has 214 lines, so "662:21" is not a place in it: the position in the
message is wrong as well. The two red cases are the ones that call a method on
the result of a call (`....find_widget("name").get_prop("value")`, lines 90
and 181); the three green ones do not. The seed runner (`bin/local/simple
test`) reports it; the defect of the seed is filed in ormastes/simple as
`doc/08_tracking/bug/seed_method_on_call_result_not_found_in_nested_call_2026-12-24.md`.

Until then the two cases prove nothing about key and text delivery to a
widget window. To do here: bind the found widget to a name before `get_prop`
at lines 90 and 181, and run the two cases again.
