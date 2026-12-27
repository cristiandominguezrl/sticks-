// Ends the person's "Sign in with Apple" link before their account is deleted.
//
// Apple asks for this when an app offers account deletion (TN3194). Nothing
// from Apple is stored: the app asks the person to confirm with Apple right
// before deleting and sends the fresh authorization code along. The code is
// traded for a token at Apple and that token is revoked straight away.
//
// It never stops a deletion. Without a code, without the key, or when Apple
// does not answer, the result is "not_revoked" and the app or page shows the
// person where to remove Sticks! themselves
// (https://support.apple.com/en-us/102571).
//
// Two function secrets, both from a "Sign in with Apple" key made in the
// Apple Developer account: APPLE_KEY_ID and APPLE_PRIVATE_KEY (the text of
// the .p8 file).

export type AppleResult = "none" | "revoked" | "not_revoked";

export interface AppleKey {
  teamId: string;
  keyId: string;
  privateKey: string;
}

type Fetch = (input: string, init?: RequestInit) => Promise<Response>;

interface Identity {
  provider?: string;
  id?: string;
  identity_data?: Record<string, unknown> | null;
}

export const APPLE_TEAM_ID = "9D7GV3TADW";
// The code comes from the app, so it belongs to the app's own identifier.
export const APPLE_APP_ID = "party.sticks.app";
const APPLE = "https://appleid.apple.com";

function base64url(bytes: Uint8Array): string {
  let text = "";
  for (const byte of bytes) text += String.fromCharCode(byte);
  return btoa(text).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
}

function encode(value: unknown): string {
  return base64url(new TextEncoder().encode(JSON.stringify(value)));
}

function readPem(pem: string) {
  // Also accepts a key pasted with the line breaks written out as "\n".
  const body = pem.replace(/\\n/g, "\n").replace(/-----[^-]+-----/g, "").replace(/\s+/g, "");
  return Uint8Array.from(atob(body), (char) => char.charCodeAt(0));
}

export async function clientSecret(
  key: AppleKey,
  clientId: string,
  now: number = Math.floor(Date.now() / 1000),
): Promise<string> {
  const signingKey = await crypto.subtle.importKey(
    "pkcs8",
    readPem(key.privateKey),
    { name: "ECDSA", namedCurve: "P-256" },
    false,
    ["sign"],
  );
  const head = encode({ alg: "ES256", kid: key.keyId });
  const claims = encode({ iss: key.teamId, iat: now, exp: now + 300, aud: APPLE, sub: clientId });
  const signature = await crypto.subtle.sign(
    { name: "ECDSA", hash: "SHA-256" },
    signingKey,
    new TextEncoder().encode(`${head}.${claims}`),
  );
  return `${head}.${claims}.${base64url(new Uint8Array(signature))}`;
}

function subjectOf(idToken: unknown): string | null {
  if (typeof idToken !== "string") return null;
  try {
    const part = idToken.split(".")[1].replace(/-/g, "+").replace(/_/g, "/");
    const claims = JSON.parse(atob(part));
    return typeof claims.sub === "string" ? claims.sub : null;
  } catch {
    return null;
  }
}

export function appleIdsOf(identities: Identity[] | null | undefined): string[] {
  return (identities ?? [])
    .filter((identity) => identity.provider === "apple")
    .map((identity) => String(identity.identity_data?.sub ?? identity.id ?? ""));
}

export async function revokeApple(
  identities: Identity[] | null | undefined,
  code: unknown,
  key: AppleKey | null,
  fetchImpl: Fetch = fetch,
): Promise<AppleResult> {
  const appleIds = appleIdsOf(identities);
  if (appleIds.length === 0) return "none";
  if (!key || typeof code !== "string" || !code || code.length > 2048) return "not_revoked";

  try {
    const secret = await clientSecret(key, APPLE_APP_ID);
    // The code works once, so neither call is repeated.
    const traded = await fetchImpl(`${APPLE}/auth/token`, {
      method: "POST",
      body: new URLSearchParams({
        client_id: APPLE_APP_ID,
        client_secret: secret,
        code,
        grant_type: "authorization_code",
      }),
      signal: AbortSignal.timeout(8000),
    });
    if (!traded.ok) return "not_revoked";
    const tokens = await traded.json();
    // The token comes straight from Apple; only end the link of the Apple
    // account this Sticks! account belongs to.
    const subject = subjectOf(tokens.id_token);
    if (!subject || !appleIds.includes(subject)) return "not_revoked";
    const token = tokens.refresh_token ?? tokens.access_token;
    if (typeof token !== "string" || !token) return "not_revoked";

    const revoked = await fetchImpl(`${APPLE}/auth/revoke`, {
      method: "POST",
      body: new URLSearchParams({
        client_id: APPLE_APP_ID,
        client_secret: secret,
        token,
        token_type_hint: tokens.refresh_token ? "refresh_token" : "access_token",
      }),
      signal: AbortSignal.timeout(8000),
    });
    return revoked.ok ? "revoked" : "not_revoked";
  } catch {
    return "not_revoked";
  }
}
