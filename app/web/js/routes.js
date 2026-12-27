// Old home-screen shortcuts and bookmarks resolve to the current pages.
const previousLinks = [
  ['/control', '/effects'], ['/lights', '/effects'], ['/scenes', '/effects'],
  ['/effects/favorites', '/effects'], ['/effects/scenes', '/effects'],
  ['/find', '/effects/sticks'], ['/sticks', '/effects/sticks'],
  ['/parade', '/live'], ['/party', '/live'],
  ['/network', '/effects/sticks'], ['/settings', '/effects/sticks'], ['/settings/live-pads', '/live'], ['/network/wifi', '/settings/network'], ['/update', '/settings/firmware']
];

// The preview server and browser share a single list of app pages. Unrecognized
// paths must remain 404s, especially requests for assets and the controller API.
const pages = new Map([
  ['/effects', ['effects','Effects']],
  ['/effects/all', ['effects','All effects']],
  ['/effects/home', ['effects','Home']],
  ['/effects/sticks', ['manage','Sticks']],
  ['/live', ['live','Live']],
  ['/live/demo', ['live','Suggested Live pads']],
  ['/games', ['games','Games']],
  ['/games/scores', ['games','Scores']],
  ['/settings/network', ['network','Network']],
  ['/settings/firmware', ['firmware','Firmware']]
]);

const games = new Map([
  ['puff', ['puff','Puff']],
  ['landing', ['stick-the-landing','Stick the Landing']],
  ['upandover', ['up-and-over','Up and Over']],
  ['baton', ['baton','Baton']],
  ['bonfire', ['bonfire','Bonfire']]
]);
export function gamePath(id, tutorial = false) {
  if (!id) return '/games';
  return '/games/' + (games.get(id)?.[0] || encodeURIComponent(id)) + (tutorial ? '/tutorial' : '');
}
export const stickPath = (id, network = false) =>
  (network ? '/settings/network/sticks/' : '/effects/sticks/') + encodeURIComponent(id);
export const libraryPath = name => name === 'heroes' ? '/effects' : '/effects/' + name;

const aliases = new Map([['/', '/effects'], ['/index.html', '/effects'], ...previousLinks]);

export function pageFor(raw) {
  const clean = raw.replace(/\/+$/, '') || '/';
  const path = aliases.get(clean) || clean;
  const page = pages.get(path);
  if (page) {
    const [screen,title] = page;
    return {path, screen, title, tab:screen === 'manage' ? 'settings' : path.split('/')[1],
      collection:screen === 'effects' ? path.split('/')[2] || 'heroes' : undefined,
      gameArgs:path === '/games/scores' ? ['scores'] : []};
  }
  const stick = /^\/(effects\/sticks|settings\/network\/sticks|stick)\/([a-zA-Z0-9_-]+)(\/wifi)?$/.exec(path);
  if (stick) {
    const network = stick[1] === 'settings/network/sticks' || !!stick[3];
    const id = stick[2];
    return {path:stickPath(id,network), screen:'stick', tab:'settings',
      title:'Stick details', id, parent:network?'/settings/network':'/effects/sticks'};
  }
  const game = /^\/games\/([a-z0-9-]+)(\/tutorial)?$/.exec(path);
  if (game) {
    for (const [id,[slug,name]] of games) {
      if (id !== game[1] && slug !== game[1]) continue;
      return { path:gamePath(id, !!game[2]), screen:'games', tab:'games',
        title:game[2] ? name+' tutorial' : name, gameArgs:game[2]?[id,'tutorial']:[id] };
    }
  }
  return null;
}

// A legacy hash takes priority even if it is pasted into a tab on a nested page.
export function currentPage({pathname,hash}) {
  const legacy = hash && pageFor('/' + hash.replace(/^#\/?/,''));
  return legacy || pageFor(pathname) || pageFor('/effects');
}
