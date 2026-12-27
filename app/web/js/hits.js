// Live overlay for the simulated strips. Match firmware/src/parade.h before the
// strip's power and gamma stages. These use the same integer units as showfx.
import { WHITE, tri, mix, dim, hash, band, newFrame, showPixel } from './showfx.js';

export const COMET_TRAVEL_MS = 340;
export const HIT_LENGTHS = {fire:4300, comet:COMET_TRAVEL_MS + 650, kick:320};
export const RELEASE_MS = {black:380, storm:450, sides:150, blind:180};
const GOLD = [255,180,70], AMBER = [255,150,40], PINK = [255,70,150];
const Q = 65536, int = Math.trunc;
const product = (x,y) => int(x*y/Q);  // 16.16 product, including values above 2^31
const fall = (age,len) => Q - int(age*Q/len);
const full = held => Math.max(0,Math.min(256,int(held*256/6000)));
export const chargeBurstMs = held => 450 + (1050*full(held) >> 8) + (1500*full(held-6000) >> 8);

function hot(c, level) {
  const out = new Uint8Array(3);
  mix(out,c,WHITE,level);
  return out;
}
function flash(f,c,level) {
  for (let k=0; k<3; k++) f.flash[k] += c[k]*level;
}
function holdLevel(held,past,attack,release) {
  const up = Math.min(256,int(held*256/attack));
  return past<=0 ? up : int(up*(release-past)/release);
}

function comet(f,age,index,A) {
  const core = hot(A,150);
  f.spCol = WHITE;
  f.spSeed = index*7919+5;
  f.spT = age*786;
  if (age < COMET_TRAVEL_MS) {
    const u = int(age*Q/COMET_TRAVEL_MS);
    const head = product((u + product(u,2*Q-u)) >> 1,69000);
    band(f,head,2500,65535,A,255);
    band(f,head,2500,30000,core,255);
    band(f,head,3000,9000,WHITE,255);
    f.spDensity = 110;
    f.spTop = head;
  } else {
    const ageTop = age-COMET_TRAVEL_MS;
    const v = fall(ageTop,650), vv = product(v,v);
    band(f,69000,2500,65535,A,product(vv,255));
    band(f,Q,3000,20000,core,product(v,255));
    band(f,Q,3000,8000,WHITE,product(vv,255));
    f.spDensity = product(v,110);
    if (ageTop<140) flash(f,WHITE,int(70*(140-ageTop)/140));
  }
}

// A volley is seeded from its start time. Each shell belongs to one stick,
// then the finale rises and bursts on all of them at the same time.
export function fireVolley(seed, count) {
  const off = hash(seed,5);
  const step = (off & 16) || count<2 ? 1 : count-1;
  const shells = [];
  for (let j=0; j<13; j++) {
    const h = hash(seed ^ Math.imul(j,2654435761),77), h2 = hash(h,1013);
    const at = j ? j*200 + h%330 : 0;
    const radius = 9000 + ((h>>>8)&255)*100;
    shells.push({at,radius,stick:((off&15)+j*step+int(j/count))%count,
      centre:16000 + ((h>>>16)&255)*140, life:550 + int(radius/60),
      col:(h>>>24)&3, rocket:(h2&7)<3 && at>=260, crackle:((h2>>>3)&3)===0});
  }
  shells.unshift({at:3000,life:1300,radius:40000,centre:32768,rocket:true,finale:true});
  return shells;
}

function fireworks(f,age,shells,index,A,B) {
  let glitter = 0, gold = false, lo = 0x7fffffff, hi = -lo;
  // The finale has priority when overlapping shells fill the band budget.
  for (const b of shells) {
    if (!b.finale && b.stick!==index) continue;
    const t = age-b.at;
    if (t<0) {
      if (b.rocket && t>=-260) band(f,int(b.centre*(t+260)/260),1200,b.finale?9000:7000,GOLD,b.finale?230:200);
      continue;
    }
    if (t>=b.life) {
      if (!b.crackle || t>=b.life+600) continue;
      const g = int(60*(b.life+600-t)/600);
      if (g>glitter) { glitter=g; gold=true; }
      lo = Math.min(lo,b.centre-b.radius);
      hi = Math.max(hi,b.centre+b.radius);
      continue;
    }
    const v = fall(t,b.life), vv = product(v,v), q = Q-v;
    const r = product(b.radius,Q-vv), level = product((v+vv)>>1,255);
    if (b.finale) {
      const tail = Math.min(r,22000)+2500;
      band(f,b.centre+r,1500,tail,hot(A,90),level);
      band(f,b.centre-r,tail,1500,hot(B,90),level);
      if (q<16384) {
        const e = 255-int(q*255/16384);
        band(f,b.centre,14000,14000,WHITE,e);
        flash(f,WHITE,int(e*3/5));
      }
      glitter = product(v,170);
      gold = true;
      lo = -0x7fffffff;
      hi = 0x7fffffff;
    } else {
      const c1 = b.col<2 ? hot(b.col ? B : A,60) : b.col===2 ? GOLD : WHITE;
      const c2 = b.radius>26000 ? hot(b.col===1 ? A : B,60) : c1;
      const tail = Math.min(r,16000)+2000;
      band(f,b.centre+r,1500,tail,c1,level);
      band(f,b.centre-r-product(q,5000),tail,1500,c2,level);
      if (q<13107) {
        const e = 255-int(q*255/13107), heart = 2500+int(b.radius/4);
        band(f,b.centre,heart,heart,WHITE,e);
        flash(f,hot(A,150),int(e*(b.radius>>8)/520));
      }
      const g = product(v,b.crackle ? 150 : 90);
      if (g>glitter) { glitter=g; gold=b.crackle; }
      lo = Math.min(lo,b.centre-r-3000);
      hi = Math.max(hi,b.centre+r+3000);
    }
  }
  f.spDensity = Math.min(glitter,200);
  f.spCol = gold ? hot(GOLD,90) : WHITE;
  f.spT = age*(gold ? 1180 : 786);
  f.spSeed = index*7919+41;
  f.spLow = lo;
  f.spTop = hi;
}

function kick(f,age,A) {
  const t = Math.max(0,age-60);
  const v = fall(t,260), up = Math.max(0,fall(age,60));
  const top = 24000 + product(20000,Q-product(up,up));
  const level = product(product(v,v),255), core = hot(A,150);
  band(f,0,top,1,WHITE,level);
  band(f,0,int(top*6/5),1,core,level);
  band(f,0,int(top*3/2),1,hot(A,70),level*7>>3);
  band(f,top+int(t*60000/260),1500,8000,core,int(level*9/10));
}

function charge(f,held,past,index,A,B) {
  const power = full(held), wild = full(held-6000);
  const base = Math.min(2000,held*10) + (11000*power>>8) + int(19768*power**3/16777216);
  const top = base + ((70000-base)*wild>>8);
  const core = 40 + (215*power*power>>16);
  const bright = hot(A,150), body = hot(A,power*100>>8);
  const depth = (200*power>>8) + (56*wild>>8);
  f.fill = true;
  f.fillTop = top;
  f.spCol = WHITE;
  f.spSeed = index*7919+97;
  if (past<0) {
    const a = Math.min(held,6000);
    let phase = int(a*5*Q/1000) + int(a*a*19*Q/12000000);
    let level = 60 + (150*power>>8);
    if (held>6000) {
      const over = held-6000, o = Math.min(over,6000);
      phase += int(over*24*Q/1000) + int(o*o*36*Q/12000000) + int((over-o)*36*Q/1000);
      level = 170 + (tri(phase/5)*(60+(25*wild>>8))>>8);
      flash(f,bright,(wild*tri(phase/3)>>8)*64>>8);
    }
    dim(f.fillCol,body,level);
    band(f,0,top,1,WHITE,core);
    const w1=int(top/3), w2=top>>2;
    band(f,top,1500,w1+1500,bright,100+(155*power>>8));
    const ph1 = int(phase*31/256)+index*13000, ph2 = int(phase*47/256)+index*20000+9000;
    band(f,w1+((top-2*w1)*tri(ph1)>>8),w1,w1,bright,60+(170*power>>8));
    band(f,top-w2-((top-2*w2)*tri(ph2)>>8),w2,w2,WHITE,40+(150*power>>8));
    if (power>80) {
      const level = int((power-80)*255/176);
      const bolts = 1+(power>=200)+(wild>50)+(wild>150);
      for (let k=0; k<bolts; k++) {
        const fr = (int(phase*(40+9*k)/256)+index*17000+k*23000)&65535;
        band(f,top+product(74000-top,fr),1200,5000+(4000*wild>>8),k&1 ? WHITE : bright,product(level,Q-(fr>>1)));
      }
    }
    f.spDensity = 40 + (180*power>>8) + (30*wild>>8);
    f.spT = phase>>>0;
    f.spTop = top;
    return 256-depth;
  }

  const len = chargeBurstMs(held), v = fall(past,len), vv = product(v,v), v4 = product(vv,vv);
  const reach = 6000 + (60000*power>>8) + (50000*wild>>8);
  const c1 = hot(A,100), c2 = hot(B,60);
  const waves = 2+(power>=150)+(power>=256)+(wild*4>>8);
  for (let w=0; w<waves && past>=w*90; w++) {
    const inv = fall(past-w*90,len-w*90), inv2 = product(inv,inv);
    let r = product(reach,Q-inv2);
    if (w===1 && waves===2) r = r*5>>3;
    const level = product((inv+inv2)>>1,120+(135*power>>8));
    const tail = Math.min(r,30000)+3000;
    const c = w%3===2 && wild ? WHITE : w&1 ? c2 : c1;
    band(f,top+r,1500,w ? tail>>1 : tail,c,w ? level*3>>2 : level);
  }
  let e = past<300 ? int((300-past)**2*255/90000)*(power*power>>8)>>8 : 0;
  for (let k=1; k<=(wild*5>>8); k++) {
    const age = past-300-(k-1)*170;
    if (age>=0 && age<140) e = Math.max(e,int((140-age)*(230-30*k)/140));
  }
  flash(f,bright,e);
  dim(f.fillCol,body,product(60+(150*power>>8),v4));
  band(f,0,Math.min(65535,top),1,WHITE,product(core,v4));
  f.spDensity = product(40+(140*power>>8)+(60*wild>>8),v);
  f.spT = past*786;
  f.spTop = wild ? 0x7fffffff : top+product(reach,Q-vv)+2000;
  return 256-int(depth*(len-past)/len);
}

function storm(white,gold,age,held,past,index,beat) {
  const level = holdLevel(held,past,150,RELEASE_MS.storm);
  const force = full(held-1500);
  const swell = beat==null ? 256 : 150+(106*(1024-(beat&1023))**2>>20);
  white.spCol = WHITE;
  white.spDensity = (36*level*swell>>16)*(256+3*force)>>8;
  white.spT = age*655;
  white.spSeed = index*7919+211;
  gold.spCol = GOLD;
  gold.spDensity = (26*level*swell>>16)*(256+3*force)>>8;
  gold.spT = age*1050+30000;
  gold.spSeed = index*7919+977;
  const spark = hot(GOLD,110);
  for (let k=0; k<3+(force*5>>8); k++) {
    const period = (k<3 ? 620+170*k : 240+45*k)+hash(index,k)%120;
    const phase = (age+hash(index,k+9)%period)%period;
    band(white,72000-int(phase*80000/period),6000,1200,spark,220*level>>8);
  }
  if ((hash(int(age/70),77)&255) < (force*56>>8))
    flash(white,WHITE,int((70-age%70)*200/70)*level>>8);
}

export function sidesBeat(age) {
  const e = Math.max(0,age-2000);
  const t = age + (e<=8000 ? int(e*e/8000) : 8000+(e-8000)*2);
  return int(t*1024/500);
}

function sides(f,held,past,index,count,A,B,beat) {
  const level = holdLevel(held,past,40,RELEASE_MS.sides);
  const side = index*2>=count ? 1 : 0;
  const c = side ? B : A, fr = beat&1023, inv = 1024-fr;
  if (((beat>>10)&1)===side) {
    const strength = (inv*inv>>12)*level>>8;
    f.fill = true;
    f.fillTop = 0x7fffffff;
    dim(f.fillCol,c,110*strength>>8);
    band(f,0,65535,1,hot(c,80),255*strength>>8);
    if (fr<340) band(f,int(fr*70000/340),1500,14000,hot(c,140),230*level>>8);
  } else if (fr>=512) band(f,0,20000,1,c,170*(inv*inv>>10)*level>>16);
  return 256-(140*level>>8);
}

function black(f,past,index,A,B) {
  const env = 256-int(past*256/RELEASE_MS.black);
  const line = int(past*Q/110);
  band(f,line,1500,18000,hot(A,60),255*env>>8);
  band(f,line>>1,1500,12000,hot(B,40),200*env>>8);
  f.spCol = WHITE;
  f.spDensity = 90*env>>8;
  f.spT = past*786;
  f.spSeed = index*7919+389;
  f.spTop = line;
}

export function makeDeck() {
  let layers = [];
  function start(id,now) {
    if (!Object.hasOwn(HIT_LENGTHS,id) && !Object.hasOwn(RELEASE_MS,id) && id!=='charge') return;
    now = int(now);
    layers = layers.filter(l => now<l.end);
    const same = layers.filter(l => l.id===id);
    const duration = HIT_LENGTHS[id];
    if (!duration && same.some(l => l.release==null)) return;
    if (duration && same.some(l => Math.abs(now-l.start)<(id==='kick'?1:80))) return;
    // Keep at most two overlapping shots, or a charge and its previous release.
    const limit = id==='comet' || id==='fire' || id==='charge' ? 2 : 1;
    if (same.length>=limit) layers.splice(layers.indexOf(same[0]),1);
    layers.push({id,start:now,end:duration ? now+duration : Infinity});
  }

  function stop(id,now) {
    for (const l of layers) if (l.id===id && l.end===Infinity) {
      l.release = Math.max(l.start,int(now));
      l.end = l.release + (id==='charge' ? chargeBurstMs(l.release-l.start) : RELEASE_MS[id]);
    }
  }

  function frame(now,index,count,pixels=180,color=null,beat=null) {
    if (!layers.length || pixels<1) return null;
    now = int(now);
    layers = layers.filter(l => now<l.end);
    if (!layers.some(l => l.start<=now)) return null;
    count = Math.max(1,count);
    const A = color ? Array.from(color,v => Math.round(v*255)) : AMBER;
    const B = color ? A.map(v => (v*3+255)>>2) : PINK;
    let under = 256, cutoff = pixels, blind = 0;
    const frames = [];
    function add() {
      const f = newFrame();
      f.step24 = int(16777216/pixels);
      f.scale = Math.fround(1/65280);
      frames.push(f);
      return f;
    }
    for (const l of layers) {
      const age = now-l.start;
      if (age<0) continue;
      const held = Math.min(l.release ?? now,now)-l.start;
      const past = l.release==null ? -1 : now-l.release;
      if (l.id==='fire' || l.id==='comet') {
        const fire = l.id==='fire';
        const env = Math.min(int(age*256/60),256,int((l.end-now)*256/250));
        under = Math.min(under,256-((fire?150:90)*env>>8));
        if (fire) {
          if (l.count!==count) { l.count=count; l.shells=fireVolley(l.start,count); }
          fireworks(add(),age,l.shells,index,A,B);
        } else comet(add(),age,index,A);
      } else if (l.id==='kick') {
        under = Math.min(under,156+int(Math.max(0,age-80)*100/80));
        kick(add(),age,A);
      } else if (l.id==='charge') {
        under = Math.min(under,charge(add(),held,past,index,A,B));
      } else if (l.id==='storm') {
        storm(add(),add(),age,held,past,index,beat);
      } else if (l.id==='sides') {
        under = Math.min(under,sides(add(),held,past,index,count,A,B,beat ?? sidesBeat(age)));
      } else if (l.id==='black') {
        const line = Math.max(0, Q-int(held*Q/140),int(past*Q/110));
        cutoff = Math.min(pixels,int((line*pixels+32767)/Q));
        if (past>=0) black(add(),past,index,A,B);
      } else if (l.id==='blind') blind = holdLevel(held,past,90,RELEASE_MS.blind);
    }
    const px = [0,0,0];
    return (out,s,i) => {
      const strength = i>=cutoff ? 0 : under/256;
      for (let k=0;k<3;k++) out[k] = out[k]*strength + WHITE[k]*blind/65280;
      for (const f of frames) {
        showPixel(f,i,pixels,px);
        for (let k=0;k<3;k++) out[k] += px[k];
      }
    };
  }
  return {start,stop,frame,clear() { layers=[]; }};
}
