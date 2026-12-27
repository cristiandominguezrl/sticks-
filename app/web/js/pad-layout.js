// Every pad shows on Live, in one fixed order. A controller can offer fewer of them.
// An order saved by the earlier arranging screen is no longer read: nothing is left to change it with.
const originals = ['charge', 'fire', 'storm', 'comet', 'black', 'sides', 'blind', 'kick'];

function available(hits) {
  const map = new Map();
  for (const id of originals) {
    const hit = hits?.find(h => h?.id === id);
    if (hit) map.set(id, hit);
  }
  return map;
}

export function chosenPads(hits) {
  return [...available(hits).values()];
}
