// Unlinks the person's sticks before their account is deleted.
//
// The fleet server (fleet/links.js, POST /fleet/forget-me) checks the
// person's own token with Supabase, so this has to happen while the token
// still works. Unlike the newsletter step, a failure here stops the
// deletion: a stick left linked to a deleted account could not be unlinked
// by anyone.

export const FLEET_FORGET_URL = "https://sticks.party/fleet/forget-me";

type Fetch = (input: string, init?: RequestInit) => Promise<Response>;

export async function forgetSticks(
  token: string,
  address: string = FLEET_FORGET_URL,
  fetchImpl: Fetch = fetch,
  tries = 2,
): Promise<boolean> {
  for (let attempt = 0; attempt < tries; attempt += 1) {
    try {
      const response = await fetchImpl(address, {
        method: "POST",
        headers: { "Authorization": `Bearer ${token}`, "Content-Type": "application/json" },
        body: "{}",
        signal: AbortSignal.timeout(8000),
      });
      // A refused token will not get better on a second try.
      if (response.status === 401 || response.status === 403) return false;
      const answer = await response.json();
      if (response.ok && answer && answer.ok === true) return true;
    } catch {
      // try once more, then give up
    }
  }
  return false;
}
