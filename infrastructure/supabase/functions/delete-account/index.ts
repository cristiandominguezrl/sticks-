// Deletes the signed-in person's own account: their sticks are unlinked,
// their newsletter row and profile picture removed, then the account itself
// (profile row, Google link and sessions cascade).
//
// Unlinking comes first and has to succeed (see fleet.ts): if the fleet
// server does not answer ok, nothing is deleted and the page says to try
// again.
//
// If they signed in with Apple, that link is ended at Apple too (see
// apple.ts). The app sends { "apple_code": "..." } for it; the answer's
// apple field says "revoked", "not_revoked" or "none".
//
// The newsletter list lives in a Google Sheet behind an Apps Script web app
// (infrastructure/newsletter-script). Its address is public, the same one the
// site's footer form posts to. If the script cannot be reached after two
// tries the account is still deleted, and the answer says
// newsletter: "failed" so the page can tell the person their address may
// still be on the list.
import "jsr:@supabase/functions-js/edge-runtime.d.ts";
import { createClient } from "jsr:@supabase/supabase-js@2";
import { APPLE_TEAM_ID, type AppleKey, revokeApple } from "./apple.ts";
import { FLEET_FORGET_URL, forgetSticks } from "./fleet.ts";

const ALLOWED_ORIGINS = new Set([
  "https://sticks.party",
  "https://www.sticks.party",
  "http://localhost:8788",
]);

function cors(req: Request): Record<string, string> {
  const origin = req.headers.get("Origin") ?? "";
  const headers: Record<string, string> = {
    "Access-Control-Allow-Headers": "authorization, x-client-info, apikey, content-type",
    "Access-Control-Allow-Methods": "POST, OPTIONS",
    "Vary": "Origin",
  };
  if (ALLOWED_ORIGINS.has(origin)) headers["Access-Control-Allow-Origin"] = origin;
  return headers;
}

function json(req: Request, status: number, body: unknown): Response {
  return new Response(JSON.stringify(body), {
    status,
    headers: { ...cors(req), "Content-Type": "application/json", "Cache-Control": "no-store" },
  });
}

const NEWSLETTER_SCRIPT_URL =
  "https://script.google.com/macros/s/AKfycbwFMXWPrfXIS3Gl6tqIzuBG0wEhkF90psRGbKmxOwBCc-Yzk2yZbwWJlq-yvSQHAstSMA/exec";

type NewsletterResult = "removed" | "not_listed" | "failed";

async function removeFromNewsletter(token: string): Promise<NewsletterResult> {
  const address = Deno.env.get("NEWSLETTER_SCRIPT_URL") ?? NEWSLETTER_SCRIPT_URL;
  for (let attempt = 0; attempt < 2; attempt += 1) {
    try {
      const response = await fetch(address, {
        method: "POST",
        body: new URLSearchParams({ action: "remove", token }),
        signal: AbortSignal.timeout(8000),
      });
      const answer = await response.json();
      if (answer && answer.ok === true) return answer.removed ? "removed" : "not_listed";
    } catch {
      // try once more, then give up
    }
  }
  return "failed";
}

function appleKey(): AppleKey | null {
  const keyId = Deno.env.get("APPLE_KEY_ID");
  const privateKey = Deno.env.get("APPLE_PRIVATE_KEY");
  return keyId && privateKey ? { teamId: APPLE_TEAM_ID, keyId: keyId.trim(), privateKey } : null;
}

// The body is optional: the website sends none.
async function appleCode(req: Request): Promise<unknown> {
  try {
    return (await req.json())?.apple_code;
  } catch {
    return undefined;
  }
}

Deno.serve(async (req: Request) => {
  if (req.method === "OPTIONS") return new Response(null, { status: 204, headers: cors(req) });
  if (req.method !== "POST") return json(req, 405, { error: "Use POST" });

  const auth = req.headers.get("Authorization") ?? "";
  const token = auth.startsWith("Bearer ") ? auth.slice(7) : "";
  if (!token) return json(req, 401, { error: "Not signed in" });

  const admin = createClient(
    Deno.env.get("SUPABASE_URL")!,
    Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!,
    { auth: { persistSession: false, autoRefreshToken: false } },
  );

  const code = await appleCode(req);

  // The account to delete is always the caller's own, read from their token.
  const { data: userData, error: userError } = await admin.auth.getUser(token);
  const user = userData?.user;
  if (userError || !user) return json(req, 401, { error: "Not signed in" });

  // While the token still works: both servers check it with Supabase.
  const unlinked = await forgetSticks(token, Deno.env.get("FLEET_FORGET_URL") ?? FLEET_FORGET_URL);
  if (!unlinked) return json(req, 502, { error: "Could not unlink your sticks. Try again." });

  const newsletter = await removeFromNewsletter(token);
  const apple = await revokeApple(user.identities, code, appleKey());

  const { error: removeError } = await admin.storage.from("avatars").remove([`${user.id}/avatar`]);
  if (removeError) return json(req, 500, { error: "Could not remove the profile picture" });

  const { error: deleteError } = await admin.auth.admin.deleteUser(user.id);
  if (deleteError) return json(req, 500, { error: "Could not delete the account" });

  return json(req, 200, { deleted: true, newsletter, apple });
});
