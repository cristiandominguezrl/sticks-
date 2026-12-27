// A visual index, also used for the pictures in guided troubleshooting.
// Daily signals precede actions someone has to start explicitly.
export const LIGHTS = [
  {
    id:'joining', see:'Cyan pulse at the base', means:'The stick is looking for a saved network.',
    detail:'Only the bottom of the stick brightens and fades. Give it a moment after power-on. A cyan comet means the connection is ready.',
    action:{ label:'Still waiting?', to:'m-cyan' }
  },
  {
    id:'joined', see:'Cyan comet going up', means:'The stick joined Wi-Fi or started Away Wi-Fi.',
    detail:'The streak travels from base to tip once. If the lights are on, your effect appears behind it. Make sure your phone is on the same network.',
    action:{ label:'Open Network', run:'network' }
  },
  {
    id:'dark', see:'No lights', means:'The stick may be off, restarting or out of power.',
    detail:'Give it a few seconds after a restart. If the stick is online, check its power switch and brightness in the app. If it’s offline, check the battery and USB cable.',
    action:{ label:'Check the power', to:'m-dark' }
  },
  {
    id:'effect', see:'Lit but missing in the app', means:'A stick can keep playing its effect without Wi-Fi.',
    detail:'A stick can keep playing when the connection drops. At startup it can also resume its saved effect after about 90 seconds of searching. Check which Wi-Fi your phone joined.',
    action:{ label:'Find a missing stick', to:'missing' }
  },
  {
    id:'setup', see:'Yellow light moving up', means:'The stick has opened its setup network.',
    detail:'Look for Add in the app. If it doesn’t appear, open Wi-Fi settings on your phone and join “Setup Stick” followed by its number. New sticks use “Setup new stick” and four characters.',
    action:{ label:'Set up Wi-Fi', to:'m-setup' }
  },
  {
    id:'failed', see:'Two red pulses at the base', means:'A Wi-Fi connection or firmware update failed.',
    detail:'If you see yellow moving up next, reconnect the stick to Wi-Fi. If this happened during an update, keep the stick powered and check its status in Firmware.',
    action:{ label:'Check Wi-Fi', to:'m-setup' }, extra:{ label:'Open Firmware', run:'firmware' }
  },
  {
    id:'identify', see:'Warm white flashes', means:'Someone used Flash to identify this stick.',
    detail:'The whole stick flashes for about three seconds, then goes back to its effect. Open a stick in Sticks and tap Flash it to match a name to a stick.',
    action:{ label:'Sticks', run:'manage' }
  },
  {
    id:'sweep', see:'White comet going up', means:'The app is testing the order of the sticks.',
    detail:'A warm white streak runs up each stick in turn over its current color. Follow the sequence from left to right. If it jumps across the room, adjust the order.',
    action:{ label:'Set the order', run:'lineup' }
  },
  {
    id:'lineup', see:'Color with dark bands', means:'Set the order is open. Each stick has its own pattern.',
    detail:'Match the color and the gaps near the top, middle or base to the picture on your phone. Tap a picture to flash that stick white. The pattern stays with the stick as you move it. Tap Done to return to your effect.',
    action:{ label:'Set the order', run:'lineup' }
  },
  {
    id:'count', see:'Blue lights with a green tip', means:'The green LED marks the count you’re testing.',
    detail:'Four blue LEDs lead up to one green LED. Counting starts at the wired end of the strip, which can be at either end of the stick. Adjust the count until the very last LED is green.',
    action:{ label:'Check the LED strip', to:'strip' }
  },
  {
    id:'updating', see:'Gold light on a blue trail', means:'Firmware is transferring. Keep the power connected.',
    detail:'The gold light rises as data arrives. It can pause while the stick waits for more data or checks the file at the top. Only the stick receiving the update shows this animation.',
    action:{ label:'Open Firmware', run:'firmware' }
  },
  {
    id:'done', see:'Mint sweep going down', means:'The stick accepted the update and is about to restart.',
    detail:'A mint wave clears the blue trail from tip to base. The stick goes dark briefly. Keep it powered until it reconnects, then check its version in Firmware.',
    action:{ label:'Open Firmware', run:'firmware' }
  },
  {
    id:'hold', see:'Red bar climbing', means:'The Boot button is held down. Release before the bar reaches the top to cancel.',
    detail:'The bar starts after 1.5 seconds. At 10 seconds the whole stick pulses red. Releasing then makes this stick forget its current Wi-Fi and restart.',
    action:{ label:'About the Boot button', to:'button' }
  }
];

export const light = id => `<canvas class="signal-stick" data-signal="${id}" aria-hidden="true"></canvas>`;
const sections = [
  ['Power & Wi-Fi', ['joining','joined','dark','effect','setup','failed']],
  ['Stick controls', ['identify','sweep','lineup','count']],
  ['Firmware updates', ['updating','done']],
  ['On the stick', ['hold']]
];

export function lightIndex(ctx) {
  const groups = [...sections];
  if (ctx.S.ota && !['picked','finished'].includes(ctx.S.ota.stage)) groups.unshift(...groups.splice(2,1));
  return {
    title:'Help',
    html:groups.map(([title,ids]) => `<section class="signal-group">
      <h3>${title}</h3>
      <ul>${ids.map(id => {
        const item=LIGHTS.find(l=>l.id===id);
        return `<li><button class="signal-link" type="button" data-act="help-act" data-to="signal-${id}">
          ${light(id)}<span><b>${item.see}</b><span>${item.means}</span></span>
        </button></li>`;
      }).join('')}</ul></section>`).join('')
  };
}

export const signalSteps = Object.fromEntries(LIGHTS.map(l => ['signal-'+l.id, () => ({
  title:l.see,
  html:`<div class="signal-detail">
    ${light(l.id)}
    <div><p class="signal-meaning">${l.means}</p><p>${l.detail}</p></div>
    </div>`,
  acts:[{...l.action,main:true},...(l.extra ? [l.extra] : [])]
})]));
