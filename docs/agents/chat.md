# Chat: fast Appwrite unit tests

For Appwrite work, run only the smallest affected unit tests by default.
`make test-chat-appwrite` runs the adapter directly in standalone Lua, without
starting or rebuilding ORCA. `make test-chat-appwrite-backend` tests Function
logic with injected REST/repository doubles. For a specific backend change,
use Node's `--test-name-pattern` to select the affected cases. UI-only edits
do not require Appwrite tests. Reuse passing results until relevant code changes.

Do not run integration or end-to-end suites, including the offline live-suite
emulator, unless the user explicitly asks for integration verification.
Appwrite integration is trusted for routine work; do not retest deployments,
accounts, native HTTP, Keychain or devices as part of unit validation.

### Manual integration checks (explicit request only)

Live Appwrite checks are strictly on demand: run them only when the user
explicitly requests live verification. Do not automatically run or propose
them after Chat edits, offline tests, builds, or deployments. This applies to
setup, cleanup, Node tests, native tests, and two-account device checks. Keep
them out of default tests and PR CI. See
[live test instructions](../../apps/chat/backend/appwrite/live/README.md).

For ordinary `apps/chat` work, run the smallest affected offline checks.
For timeline, photo presentation, or footer changes, `make test-chat-ui` runs
focused offline tests using the existing binary, without rebuilding the
engine. Run a single test file directly when only that behavior is affected.
Rebuild when native code/API changes or the binary is missing; broaden offline
testing only for shared behavior, failures, or unresolved concerns. Do not
repeat successful checks without a relevant change. A UI-only edit does not
require live backend, Keychain, or device verification.

```bash
make test-live-setup                       # once, or reconnect expired sessions
make test-live                             # supported features on real Appwrite
CHAT_LIVE_ONLY=discovery,direct,messages make test-live  # focused iteration
CHAT_LIVE=1 make test-chat-live             # actual Lua/native client, macOS
```

During an explicitly requested live check, select the affected suites. Run the
full suite only when full live verification is requested. Run Node and native live suites
sequentially when they share accounts: normalization, locks and lookup rate
limits can interfere with concurrent runs. Choose native checks for requested
verification of Account authentication, session storage/renewal, native HTTP,
or photo processing/transport. Include a two-account device pass only when
requested. Network and macOS Keychain access must be available. A skipped or
emulated run is not live verification; focused checks do not establish full
end-to-end integration coverage.

Reuse Alice/Bob/Carol/Dave in the ignored
`apps/chat/backend/.live-accounts.json` (mode 0600). The Appwrite plugin can
create the accounts; setup signs them in and initializes usernames. Never print
or commit passwords, cookies, JWTs or server keys, and never bundle the accounts
file in the Function archive. Tests use ordinary user sessions. Provision Dave's
verified-email fixture through the Appwrite plugin; this checks discovery,
not OTP delivery. No server key is needed for these assertions. Use the plugin
for administrative fixture setup/cleanup; never broaden the app's permissions.
Report skipped cases, retained test data, target project, active deployment and
test results. Deployments must contain the routes being tested; record stale
deployment failures rather than substituting mocks. Preserve existing project
permissions and unrelated users/data.

When requested, `make test-live` tests supported features. `CHAT_LIVE_ONLY=parity make test-live`
is an optional exploratory backlog, whose TODO probes do not establish parity.
Reactions/emoji, videos and calls are not current acceptance requirements; see
[the scoped roadmap](../../apps/chat/PRODUCT.md#current-scope-and-deferred-work).
