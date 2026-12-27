// Browser illustrations of the Mini controller. Coordinates and time follow
// lights.cpp, compose.h and updatepearl.h. This module has no device access.
// A stand-in scene, synthetic packet progress and the gaps between replays
// are examples. The optical response belongs to the app's LuminousStick.
const tau = 2 * Math.PI;
const clamp = x => Math.min(1, Math.max(0,x));
const ease = x => { const c = clamp(x); return c*c*(3-2*c); };
const bell = x => Math.abs(x) >= 1 ? 0 : (1-x*x)**2;
const lump = x => Math.abs(x) >= 1 ? 0 : (.5+.5*Math.cos(x*Math.PI))**2;
const pulse = x => .5-.5*Math.cos(x);

// Representative, legible frames for reduced motion and offscreen stills.
export const still = {
  joining:1.2, joined:.53, dark:0, effect:1, setup:2.5, failed:.4,
  identify:.1, sweep:.54, lineup:0, count:0, updating:3.6, done:.83, hold:5.1
};
export const fixed = ['lineup','count','dark'];

function pearl(x,t,done) {
  // Example transfer pauses partway up, resumes, and holds for verification.
  const head = done ? 1 : Math.min(1,(Math.min(t,2.8)+Math.max(0,t-3.8))/5.5);
  const end = done ? Math.max(0,t-.32) : 0;
  const turn = ease((end-.06)/.205), y = 1.14-1.30*ease((end-.18)/.65);
  const d = .008+.984*head-x, bed = ease((d+.008)*16);
  const sea = bed*(.25+.75*ease(1-d*1.9));
  const gold = (1-turn)*(.25*bell(d*10.4)+.49*bell(d*30))*(.94-.06*Math.cos(t*2.4));
  const mint = turn*bell((x-y)*6.1);
  const fade = end >= .83 ? 0 : (done ? 1 : .3+.7*ease(t/.24))*ease((y+.14-x)*4.2);
  return [fade*(.042*bed+gold+.17*mint),fade*(.038*bed+.15*sea+.71*gold+.26*mint),fade*(.182*bed+.27*gold+.14*mint)];
}

export function signalPixel(id,t,x,i,n) {
  const foot = clamp((.13-x)/.06);
  switch (id) {
    case 'joining': {
      const v = (.1+.26*pulse(t*2.6))*foot;
      return [0,v*.75,v];
    }
    case 'joined':
    case 'sweep':
    case 'effect': {
      const d = (t % 2.35)*1.15-.04-x;
      const v = .08+.9*pulse(tau*(x*1.55-t*.23));
      // The running effect can be anything. The join comet reveals it below.
      const rgb = id === 'sweep' ? [.12,.004,.05] : [.16*v*v,.008*v,.21*(1-v)];
      if (id === 'effect') return rgb;
      if (d < 0) return id === 'joined' ? [0,0,0] : rgb;
      const w = 1.25*clamp(1-d/.34)**3, hot = .9*clamp(1-d/.03);
      const light = id === 'joined' ? [hot*.5,.75*w+.9*hot,w+hot] : [w+hot,.85*w+hot,.6*w+hot];
      return rgb.map((v,k) => v+light[k]);
    }
    case 'setup': {
      const v = .02+.5*lump(((t*.3)%1.4-.2-x)/.2);
      return [v,.78*v,.02*v];
    }
    case 'failed': {
      const e = t%2.2;
      const v = e<1.6 ? .55*pulse(e/.8*tau)*foot : 0;
      return [v,.04*v,.06*v];
    }
    case 'identify': {
      const e=t%4.8;
      const v = e>=3 ? 0 : e*1.5%1 < .5 ? 1 : .04;
      return [v,v*.95,v*.8];
    }
    case 'lineup': return Math.abs(x - .76) < .049 ? [0,0,0] : [0,.82*.46,.46];
    case 'count': {
      // Four blue packages, one green. The example starts at the bottom.
      const k = Math.floor(n*.8)-i;
      if (k < 0) return [0,0,0];
      if (!k) return [0,1,60/255];
      if (k <= 4) return [0,0,(12+(4-k)*14)/255];
      return [5/255,4/255,2/255];
    }
    case 'updating': return pearl(x,t%7.6,false);
    case 'done': return pearl(x,t%1.85,true);
    case 'hold': {
      // Start the example at the beginning of the red bar, after 1.5s held.
      const e=t%10.7, h=Math.max(.02,e/8.5);
      return [h>=1 ? .3+.25*pulse(t*6) : (x<h ? .3 : 0)+.3*lump((x-h)/.05),0,0];
    }
    default: return [0,0,0];
  }
}

export function drawSignal(st,id,t) {
  const n=st.s.length;
  for (let i=0; i<n; i++) {
    const rgb = signalPixel(id,t,st.s[i],i,n);
    // The main preview boosts dim scenes. Keep contrast in the guide so the
    // low point of the cyan pulse and the update trail remain distinguishable.
    const scale = id === 'count' ? .9 : id === 'setup' ? .58 : id==='identify' && rgb[0] < .1 ? .15 : .45;
    for (let k=0; k<3; k++) st.col[i*3+k]=rgb[k]*scale;
  }
}
