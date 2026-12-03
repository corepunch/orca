# Orca Chat on Google Play

## What exists today

- Android and iPhone ship the same Chat client and default to the same Octopus
  Appwrite project and Chat Function in Frankfurt. The client supports text
  messages, groups, channels, public posts, and shared account profiles.
  Historical backend and native-client round trips are recorded in the
  [Chat README](../README.md). Those records do not include an Android-to-iPhone
  round trip with this release.
- Android uses its Keystore for session persistence and a browser Custom Tab
  for OAuth. To enable Google sign-in, register `org.orca.chat` as an Android
  platform in the existing Appwrite project. Appwrite uses a Google OAuth
  **Web application** client with the redirect URI shown in its dashboard. Keep
  its client secret in Appwrite. See the [provider setup](../backend/appwrite/README.md#magic-links-and-sign-in-with-apple).
- Android's emulator smoke launches the app and sends a declined Google
  OAuth callback without contacting Appwrite. The previous workflow last
  passed at [`64619f98`](https://github.com/corepunch/orca/actions/runs/43690191197).
  Its most recent run before this release work failed linking `luaopen_orca_contacts`
  and skipped the smoke. See the [failed run](https://github.com/corepunch/orca/actions/runs/44784441099).
- Android photo picking/processing and push notifications are unsupported in
  the current platform port. Confirm the foreground text experience before
  advertising Android support. See [Android runtime](../../../docs/ANDROID.md).

## First Android build and test track

1. In a verified [Play Console](https://play.google.com/console) developer
   account, create **Orca Chat** as a free app with package ID `org.orca.chat`.
   Keep the package ID stable. A new developer account has a one-time US$25
   registration fee; complete identity and any physical Android-device
   verification requested in the dashboard. [Get started](https://support.google.com/googleplay/android-developer/answer/6112435) ·
   [Create an app](https://support.google.com/googleplay/android-developer/answer/9859152).
2. Upload the signed `.aab` to the **Internal testing** track and enrol in
   Play App Signing. Keep the upload key backed up and increment `versionCode`
   for each Play upload. The downloadable `.apk` is the directly installable
   package. New Play apps use an Android App Bundle, target Android 16
   (API 36) or later, and must support 16 KB pages on applicable 64-bit devices.
   [App bundles](https://developer.android.com/guide/app-bundle) ·
   [Target API](https://support.google.com/googleplay/android-developer/answer/11926878) ·
   [16 KB support](https://developer.android.com/guide/practices/page-sizes).
3. Decide how APKs from GitHub Pages and Play should update one another. The
   same package can update across channels if both installed APKs use the same
   app signing certificate. To keep them compatible, provide Play the app
   signing key you use for the downloadable APK, or distribute a signed APK from
   Play Console. Keep the upload key separate. [Signing and distribution](https://developer.android.com/guide/app-bundle/faq).
4. Install from the internal test link on a real Android phone. Use one test
   account there and a different one on iPhone. Verify text delivery in both
   directions, refresh, history, sign-out and session restoration, and a
   successful OAuth return. Verify blocking and reporting, first-run policy
   acceptance, and the account-deletion flow with a disposable account before
   production. [Testing tracks](https://support.google.com/googleplay/android-developer/answer/9845334).

## Before production review

- Prepare the listing name and descriptions, support email, a 512 × 512 icon,
  a 1024 × 500 feature graphic and at least two phone screenshots captured from
  Android. Complete content rating, intended audience, any ads declaration and
  App access. Provide a working reviewer account and reusable sign-in
  instructions without a one-time email/third-party challenge. Document how to
  reach messages, groups and public posts. Use [App content](https://support.google.com/googleplay/android-developer/answer/9859455)
  and [listing assets](https://support.google.com/googleplay/android-developer/answer/9866151).
- Complete Data safety using the Android build's actual flows: Appwrite
  account and session details, profiles, messages and attachments, public posts,
  invitations, reports and blocks, and any configured OAuth providers. Use the
  [published privacy policy](https://corepunch.github.io/orca/chat/privacy/)
  and the [account-deletion page](https://corepunch.github.io/orca/chat/delete-account/).
  Verify both URLs before submission. The app already includes a deletion
  screen and a background worker implementation. Verify the deployed Octopus
  schema, Function, worker events and recovery schedule before relying on them.
  [Data safety](https://support.google.com/googleplay/android-developer/answer/10787469) ·
  [Account deletion](https://support.google.com/googleplay/android-developer/answer/13327111).
- Chat already has community rules, user and content reporting, user blocking,
  and an operator moderation queue. Rules acceptance is currently optional in
  the UI. Before review, require acceptance before sending messages or
  creating public posts and other user-generated content. Verify reporting and
  blocking for public posts as well as messages in the deployed service.
  [User-generated content policy](https://support.google.com/googleplay/android-developer/answer/18265346#zippy=%2Cuser-generated-content).
- If listed under **Social**, complete the Child Safety Standards declaration
  with published standards, an in-app reporting path, a named safety contact,
  and an operational procedure for handling and reporting CSAM. If the intended
  audience includes children, review the additional Families requirements for
  chat and public posts before selecting those age groups. [Child Safety Standards](https://support.google.com/googleplay/android-developer/answer/14747720) ·
  [Families policies](https://support.google.com/googleplay/android-developer/answer/9893335).
- Personal developer accounts created after November 13, 2023 need a
  closed test with at least **12 opted-in testers for 14 continuous days** and
  Play approval for production access. Internal testing alone cannot satisfy
  this requirement. [Production access requirements](https://support.google.com/googleplay/android-developer/answer/14151465).
