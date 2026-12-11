# SmartCrossing Dashboard V2.1
For SmartCrossingCloud_V3.ino (no firmware change required). Educational tabletop railway model.

## Website
The existing Vercel project is smartcrossing. The source is in src/; serve that folder as static files. It uses the existing EMQX MQTT-over-WSS endpoint (port 8084, /mqtt) and MQTT v3.1.1. Enter the same host, topic prefix (crossing/demo01), MQTT username and password in Settings. For commands, select Operator controls after connecting with a broker account permitted to publish to the command topic. Read-only is the initial setting. Credentials are never saved in local history.

The map represents phases and sensor detections, not precise train coordinates. Gate indications represent requested servo positions; independent position feedback is absent. Buzzer state means alarm requested. The V3 fields map to the three sonars followed by Hall, IR entry and IR exit. Missing diagnostics are displayed as unknown. Commands require fresh telemetry and use session:stamp:action; the firmware independently decides whether to apply them. Auto release, Open and Test are only enabled with idle/clear inputs; Close remains available in other fresh phases. No automatic retries.

## History and analytics
The browser observes transitions, keeps up to 12,000 events per host/topic in localStorage and offers JSON export/import. Counts and durations are observations, not guaranteed totals; missing packets may hide events. A connection gap resets crossing duration inference. The dashboards do not invent events, vehicle counts, or position. Use the existing logger to collect observations even when no dashboard tab is open.

## Optional logger (maintained separately; not included in this folder)
1. Preserve your existing logger settings.json, CA certificate and data directory. Replace only logger.py with this version. Older JSONL archives remain compatible.
2. Run python -m pip install -r requirements.txt if not already installed.
3. Run python logger.py; the logger stores V3 fields, including ~1-second sample timestamps, in SQLite and exports completed six-hour UTC windows as JSONL.
4. The existing Supabase setup is optional for the dashboard: if configured, the logger uploads completed prior UTC days to crossing_samples. Run archive.sql in the Supabase SQL editor only if the table has not been set up. Keep the service key on the laptop; never paste it into the web dashboard. The website does not yet have an authenticated Supabase read integration or continuous cloud collection. Use Event History > Import archive to load JSONL directly.
5. Do not overwrite existing settings.json with the example. The laptop must be running and connected for telemetry collection. Legacy readings are accepted, with missing fields shown as unknown.

## Verification
- node --test tests/*.test.js (6 core tests and 1 mocked browser-application integration test).
- node --check src/core.js and src/app.js; Python syntax compilation of logger.py.
- Browser test in tests/browser.js uses a mocked MQTT transport and requires Playwright + a Chromium installation and a static local server on port 8765. It was not executable in the authoring environment because Chromium was unavailable. Actual hardware, broker credentials and Supabase credentials are not tested by mocks.

## Connection diagnostics (V2.1)
Live means valid telemetry received within 3.5 seconds; Delayed is 3.5–15 seconds; Device telemetry offline means no valid packet for at least 15 seconds. A separate status identifies browser-to-broker disconnection or subscription rejection. The dashboard retains visibly stale readings, but no control request is allowed after 2 seconds without fresh data. Reconnection also requires a new valid packet before controls re-enable. Connection diagnostics show session changes, accepted/invalid/ignored packet counters, gaps and broker reconnections. A session change suggests device MQTT reconnection, not proof of a power reset. No firmware changes.
