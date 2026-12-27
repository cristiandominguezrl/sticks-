# Newsletter list script

`Code.gs` is the Google Apps Script web app in front of the "Sticks!
newsletter signups" sheet. The site's footer form posts to it, and so does the
newsletter switch in a person's account.

## What it does

| Who calls | Sends (form-encoded POST) | Result |
| --- | --- | --- |
| Footer form | `email`, `page`, `website` (trap) | Adds the address once. Answers `{"ok":true}` or `{"ok":false,"error":"email"}`, as before. |
| Account switch | `action=account`, `subscribed=true` or `false`, `token` = the person's Supabase access token | Adds, re-subscribes or unsubscribes the address that Supabase reports for that token. Answers `{"ok":true,"subscribed":…}` or `{"ok":false,"error":"auth"}` (not signed in), `"bad"` (bad request), `"upstream"` (Supabase did not answer). |
| Account deletion | `action=remove`, `token` | Deletes that person's own row. Answers `{"ok":true,"removed":true or false}`, or the same errors. |

Unsubscribing writes the time into column D, "unsubscribed". An empty D means
subscribed, so rows that are in the sheet today stay as they are. A row is
deleted only when its owner deletes their account. Someone who unsubscribed and uses the footer form again is
subscribed again.

From the account page:

```js
await fetch(NEWSLETTER_SCRIPT_ADDRESS, {
  method: 'POST',
  body: new URLSearchParams({ action: 'account', subscribed: String(on), token: session.access_token }),
});
```

No extra headers: a custom header makes the browser ask first, and Apps
Script cannot answer that.

## Test

`npm test` runs `Code.gs` in Node against stand-ins for the sheet and
Supabase.

## Putting a new version live

The address in the site's `js/config.js` stays the same if the existing
deployment is updated, not replaced.

1. Open the sheet "Sticks! newsletter signups", then Extensions, Apps Script.
2. Copy the `SHEET_ID` line of the script that is there. Replace the whole
   script with `Code.gs` from here and put that line back in place of the
   placeholder. Save.
3. Deploy, Manage deployments, the pencil on the existing deployment,
   Version: New version, Deploy.
4. In the editor, pick the function `authorize` and press Run. Google asks
   once to allow the script to "connect to an external service". That is the
   call to Supabase that checks who is signed in. Allow it. Until then the
   footer form works and the account actions answer `upstream`.
