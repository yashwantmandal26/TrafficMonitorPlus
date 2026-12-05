# Quick Panel navigation and scrolling

The fixed-size panel now has three primary tabs: Overview, Processes and Storage. Overview uses All activity, Network, and CPU & RAM filters; scrolling no longer changes filters or hidden pages.

A visible scrollbar supports dragging the thumb and clicking its track. Mouse wheel, precision-wheel accumulation, arrows, Page Up/Page Down, Home and End move through the clipped content viewport. Header, filters, and bottom actions stay fixed. Processes and drives use continuous lists; only visible row controls can receive clicks or keyboard focus. Network labels distinguish current speed from today's accumulated data.

Regression coverage includes wheel movement, scrollbar drag to the exact end, keyboard Home/End, last-drive access, clipped hit targets, and clamping after a list shrinks. The labelled development preview was visually checked for the simplified navigation and continuous Overview scrolling. The subsequent computer-use session was stopped through Escape; remaining verification uses automated tests.

Final regression run: **18/19 passed**. The updated Quick Panel interaction test passed (wheel scrolling, thumb drag to the exact end, Home/End, last-drive clicks, viewport clipping and fixed frame/footer). The separate shared taskbar `render_target_failure_and_recovery` desktop pixel test failed at its first visibility check; it was not weakened or treated as passing. Telemetry and live network checks passed.

The root executable and earlier `out/Release` copy are updated by the path/hash-verified launch helper after a successful live-capture integration check. Build SHA-256: `92E32B593D97E14560848273C2BA4F5F3805B0AA761B8769AA17997576E9508A`.
