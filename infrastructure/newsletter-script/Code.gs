// Sticks! newsletter list: a Google Apps Script web app in front of the
// "Sticks! newsletter signups" sheet. Deployed as "Execute as: Me",
// "Who has access: Anyone".
//
// Sheet, first tab, row 1 is the header:
//   A signup time | B email (lower case) | C page | D unsubscribed (time, or empty)
// A row with nothing in D is subscribed. A row is deleted only when its
// owner deletes their account.
//
// Two kinds of POST, both form-encoded:
// 1. The site's footer form: email, page, website (a trap field). No sign-in.
//    Adds the address once. If that address had unsubscribed, it is
//    subscribed again.
// 2. The newsletter switch in an account: action=account, subscribed=true or
//    false, token=<the person's Supabase access token>. The script asks
//    Supabase whose token it is and uses only that address, so nobody can
//    add or remove someone else's. The token is never written or logged.
// 3. Account deletion: action=remove, token=<the same token>. Deletes that
//    person's own row, so a deleted account leaves no address behind.

// Keep this line from the script that is deployed now.
const SHEET_ID = 'PUT-THE-SHEET-ID-HERE';

// Both values are public.
const SUPABASE_URL = 'https://sfsahxcezvvalmolhmgi.supabase.co';
const SUPABASE_PUBLISHABLE_KEY = 'sb_publishable_RYAZM9aq0Kx5PdntJs91-w_8GJwrLJm';

const COL_EMAIL = 2;
const COL_UNSUBSCRIBED = 4;

function doPost(e) {
  const p = (e && e.parameter) || {};
  if (p.action === 'account') return json(accountSwitch(p));
  if (p.action === 'remove') return json(accountRemove(p));
  return json(footerSignup(p));
}

function doGet() { return json({ ok: true }); }

function footerSignup(p) {
  const email = String(p.email || '').trim().toLowerCase();
  // "website" is a hidden field people never fill in; bots do
  if (p.website) return { ok: true };
  if (!validEmail(email)) return { ok: false, error: 'email' };
  withSheet(function (sheet) {
    setSubscription(sheet, email, true, p.page);
  });
  return { ok: true };
}

function accountSwitch(p) {
  const wanted = p.subscribed === 'true' ? true : p.subscribed === 'false' ? false : null;
  if (wanted === null) return { ok: false, error: 'bad' };
  const who = checkedToken(p);
  if (who.error) return { ok: false, error: who.error };

  withSheet(function (sheet) {
    setSubscription(sheet, who.email, wanted, 'account');
  });
  return { ok: true, subscribed: wanted };
}

function accountRemove(p) {
  const who = checkedToken(p);
  if (who.error) return { ok: false, error: who.error };
  let removed = false;
  withSheet(function (sheet) {
    const index = emailsIn(sheet).indexOf(who.email);
    if (index !== -1) {
      sheet.deleteRow(index + 2);
      removed = true;
    }
  });
  return { ok: true, removed: removed };
}

// Shaped like a signed token, so junk never costs a request to Supabase.
function checkedToken(p) {
  const token = String(p.token || '');
  if (token.length > 4096 || !/^[\w-]+\.[\w-]+\.[\w-]+$/.test(token)) return { error: 'auth' };
  return emailForToken(token);
}

function emailsIn(sheet) {
  const last = sheet.getLastRow();
  return last > 1 ? sheet.getRange(2, COL_EMAIL, last - 1, 1).getValues().map(function (r) {
    return String(r[0]).trim().toLowerCase();
  }) : [];
}

// Asks Supabase whose token this is. Only a confirmed address counts.
function emailForToken(token) {
  let response;
  try {
    response = UrlFetchApp.fetch(SUPABASE_URL + '/auth/v1/user', {
      method: 'get',
      headers: { apikey: SUPABASE_PUBLISHABLE_KEY, Authorization: 'Bearer ' + token },
      muteHttpExceptions: true,
    });
  } catch (err) {
    return { error: 'upstream' };
  }
  const status = response.getResponseCode();
  if (status === 401 || status === 403) return { error: 'auth' };
  if (status !== 200) return { error: 'upstream' };
  let user;
  try {
    user = JSON.parse(response.getContentText());
  } catch (err) {
    return { error: 'upstream' };
  }
  const email = String((user && user.email) || '').trim().toLowerCase();
  if (!validEmail(email) || !user.email_confirmed_at) return { error: 'auth' };
  return { email: email };
}

// The one place that changes the sheet. Subscribing adds the address if it is
// not there, or empties its "unsubscribed" cell. Unsubscribing stamps that
// cell. Nothing else in an existing row is touched.
function setSubscription(sheet, email, subscribed, page) {
  const index = emailsIn(sheet).indexOf(email);
  if (index === -1) {
    if (subscribed) {
      // a leading apostrophe keeps Sheets from treating the text as a formula
      sheet.appendRow([new Date(), "'" + email, "'" + String(page || '').slice(0, 200)]);
    }
    return;
  }
  const cell = sheet.getRange(index + 2, COL_UNSUBSCRIBED);
  const isOff = String(cell.getValue()) !== '';
  if (subscribed && isOff) cell.clearContent();
  if (!subscribed && !isOff) {
    const header = sheet.getRange(1, COL_UNSUBSCRIBED);
    if (String(header.getValue()) === '') header.setValue('unsubscribed');
    cell.setValue(new Date());
  }
}

function withSheet(work) {
  const lock = LockService.getScriptLock();
  lock.waitLock(10000);
  try {
    work(SpreadsheetApp.openById(SHEET_ID).getSheets()[0]);
  } finally {
    lock.releaseLock();
  }
}

function validEmail(email) {
  return email.length <= 254 && /^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(email);
}

function json(o) {
  return ContentService.createTextOutput(JSON.stringify(o)).setMimeType(ContentService.MimeType.JSON);
}

// Run this once from the editor after a change that needs a new permission.
// It makes one harmless request, so Google asks the owner to allow outside
// requests. Web visitors can never reach it.
function authorize() {
  UrlFetchApp.fetch(SUPABASE_URL + '/auth/v1/settings', { headers: { apikey: SUPABASE_PUBLISHABLE_KEY } });
}
