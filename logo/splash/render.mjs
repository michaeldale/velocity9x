// Run with Node and FFmpeg on the authoring machine. No runtime dependencies in the driver.
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';

// Contours in velocity9x-logo-concept.png coordinates. The counter winds backwards.
const outer = [[428,324],[580,324],[512,502],[257,609],[460,471],
  [356,471],[347,469],[339,464],[333,456],[330,447],[331,437],
  [368,358],[384,344],[401,333],[415,327]];
const inner = [[430,372],[419,377],[399,417],[402,422],[483,422],[507,372]];
const clamp = x => Math.max(0,Math.min(1,x));
const smooth = x => clamp(x)**2 * (3-2*clamp(x));
const bell = x => Math.exp(-x*x);
const mix = (a,b,t) => a+(b-a)*t;
const unit = v => v.map(c=>c/Math.hypot(...v));
const dot = (a,b) => a.reduce((s,c,i)=>s+c*b[i],0);
const W = 1920, H = 1440, fps = 60;
const pixels = Buffer.alloc(W*H*3);
const depth = new Float32Array(W*H);

// Inset both contours for the bevel, with a limited mitre at the lightning tip.
function inset(loop,d) {
  const normals = loop.map(([x,y],i)=>{
    const [u,v] = loop[(i+1)%loop.length];
    return unit([y-v,u-x]);
  });
  return loop.map(([x,y],i)=>{
    const a = normals[(i+loop.length-1)%loop.length], b = normals[i];
    const n = unit([a[0]+b[0],a[1]+b[1]]);
    const r = Math.min(d/dot(n,b), (x===257 ? 9 : 2.8)*d);
    return [x+n[0]*r,y+n[1]*r];
  });
}

// Even-odd polygon fill. Interpolate inverse camera distance along each span.
function fill(loops,paint) {
  const edges = [];
  let top = H, bottom = 0;
  for (const points of loops) {
    let a = points.at(-1);
    for (const b of points) {
      top = Math.min(top,b[1]);
      bottom = Math.max(bottom,b[1]);
      if (a[1]!==b[1]) edges.push(a[1]<b[1] ? [a,b] : [b,a]);
      a = b;
    }
  }
  for (let y=Math.max(0,Math.ceil(top));y<Math.min(H,bottom);y++) {
    const cuts = [];
    for (const [a,b] of edges) {
      if (y<a[1] || y>=b[1]) continue;
      const f = (y-a[1])/(b[1]-a[1]);
      cuts.push([mix(a[0],b[0],f),mix(a[2],b[2],f)]);
    }
    cuts.sort((a,b)=>a[0]-b[0]);
    for(let i=0;i+1<cuts.length;i+=2) {
      const [x0,z0] = cuts[i], [x1,z1] = cuts[i+1];
      const step = (z1-z0)/(x1-x0);
      for(let x=Math.max(0,Math.ceil(x0));x<Math.min(W,x1);x++) {
        const p = y*W+x, z = z0+(x-x0)*step;
        if (z>depth[p]) {
          depth[p]=z;
          paint(x,y,p*3);
        }
      }
    }
  }
}

function render(t) {
  pixels.fill(0);
  depth.fill(0);
  const fade = smooth(t/.115)*smooth((2-t)/.24);
  const turn = 1-(1-clamp(t/.93))**2;
  const yaw = (-92*(1-smooth(t/.79))+10*bell((t-.77)/.16)-4*smooth((t-.85)/.27))*Math.PI/180;
  const pitch = .32*(1-turn)-.065;
  const cy = Math.cos(yaw), sy = Math.sin(yaw), cx = Math.cos(pitch), sx = Math.sin(pitch);
  function rotate(x,y,z) {
    const k = z*cy-x*sy;
    return [x*cy+z*sy,y*cx-k*sx,y*sx+k*cx];
  }
  const size = 2.2*(.46+.54*turn+.26*bell((t-.42)/.22));
  const ox = W/2+size*(-22+116*smooth((t-.45)/.46)-240*(1-turn)**2);
  const oy = H/2+size*(5+60*(1-turn));
  function project([x,y],z) {
    const [u,v,w] = rotate(x-430,y-454,z);
    const inv = 900/(900-w);
    return [ox+u*size*inv,oy+v*size*inv,inv];
  }
  function rgb(i,r,g,b) {
    pixels[i] = Math.min(255,Math.max(0,r)*fade);
    pixels[i+1] = Math.min(255,Math.max(0,g)*fade);
    pixels[i+2] = Math.min(255,Math.max(0,b)*fade);
  }

  // Individual speed fins fly in from the left and lock behind the mark.
  const fins = [
    [[[302,345],[368,345],[363,355]],[174,201,219]],
    [[[213,367],[359,354],[344,385]],[132,161,189]],
    [[[146,409],[340,389],[321,429]],[185,208,220]],
    [[[221,453],[316,436],[321,455],[333,476],[424,482],[399,496]],[0,196,201]],
    [[[123,513],[391,496],[349,534]],[117,49,239]],
  ];
  for(let i=0;i<5;i++) {
    const x = 61+i*33, y = 457+(i%2?10:-14), w = 22-i*1.5;
    fins.push([[[x+3,y],[x+w+3,y],[x+w,y+w],[x,y+w]],i%2?[128,50,245]:[0,203,201]]);
  }
  fins.forEach(([points,color],i)=>{
    const f = smooth((t-.5-.028*i)/.37);
    if (!f) return;
    const fin = points.map(([x,y])=>[ox+size*(x-430-(1-f)*650),oy+size*(y-454),.55+i*.001]);
    const min = Math.min(...fin.map(p=>p[1]));
    const dy = Math.max(...fin.map(p=>p[1]))-min;
    fill([fin],(x,y,k)=>{
      const u = (y-min)/dy;
      const v = f*(.96-.42*u+.28*bell((u-.12)/.1)+.18*Math.sin(x/93));
      const h = f*(65*bell(u/.052)+120*bell(((x-ox)/size+550-800*(t-.88))/52));
      rgb(k,color[0]*v+h,color[1]*v+h,color[2]*v+h);
    });
  });

  // Orange enamel faces, polished chamfers and a deeper copper extrusion.
  const light = unit([-.45,-.78,.53]);
  const sweep = -260+760*(t-.83);
  function material(normal,face) {
    const [nx,ny,nz] = normal;
    const lit = Math.max(0,dot(normal,light));
    const reflected = ny*2*nz;
    const rim = 1-Math.abs(nz);
    const edge = (1-face)*(.28+.7*lit+.32*bell((reflected+.74)/.16));
    return (x,y,i)=>{
      const u = (x-ox)/size, v = (y-oy)/size;
      const line = u+.44*v;
      const flash = bell((line-sweep)/36)+.35*bell((line-sweep+50)/8);
      const stripe = bell((line+75+nx*360)/76);
      const gloss = .5+.5*Math.tanh((-v-39+.11*u+ny*155)/2);
      const a = face*(.7+.27*lit-.0012*v+.11*stripe+.12*gloss)
        +edge*(.82+.23*Math.sin((v+nx*110)/35));
      const white = face*(26*gloss+14*stripe+145*flash)
        +(1-face)*(130*lit**5+105*bell((reflected+.74)/.12)+80*flash+35*rim*stripe);
      rgb(i,286*a+white,105*a*a+white,5*a+white*.86);
    };
  }
  const profile = [[5,-24],[0,-19],[0,17],[2,21],[6,24]];
  for (const [d,z] of [profile[0],profile.at(-1)]) {
    fill([outer,inner].map(loop=>inset(loop,d).map(p=>project(p,z))),
      material(rotate(0,0,Math.sign(z)),1));
  }
  for (const loop of [outer,inner]) {
    let prev;
    for (const [d,z] of profile) {
      const ring = inset(loop,d).map(p=>project(p,z));
      if (prev) {
        for (let i=0;i<ring.length;i++) {
          const j=(i+1)%ring.length;
          const [nx,ny] = unit([loop[j][1]-loop[i][1],loop[i][0]-loop[j][0]]);
          const n = unit(rotate(nx,ny,(d-prev.d)/(z-prev.z)));
          fill([[prev.ring[i],prev.ring[j],ring[j],ring[i]]],material(n,0));
        }
      }
      prev = {d,z,ring};
    }
  }

  // A short glint as the highlight reaches the upper corner.
  const glint = bell((t-1.29)/.052);
  if (glint>.001) {
    const [x0,y0] = project(outer[1],17);
    for(let y=Math.floor(y0)-110;y<y0+110;y++) {
      for(let x=Math.floor(x0)-245;x<x0+245;x++) {
        const u=x-x0,v=y-y0,k=3*(y*W+x);
        const f = glint*(235*bell(v/3)*bell(u/118)+180*bell(u/3)*bell(v/50)
          +340*bell(Math.hypot(u,v)/15)+78*bell(Math.hypot(u,v)/58));
        rgb(k,pixels[k]+f,pixels[k+1]+.86*f,pixels[k+2]+.61*f);
      }
    }
  }
  return pixels;
}

// Sample the original frames for both the GIF and the driver size study.
const width = 480, height = 360, count = 60;
const ff = spawn('ffmpeg',[
  '-loglevel','error','-y','-f','rawvideo','-pix_fmt','rgb24','-video_size',W+'x'+H,
  '-framerate',String(fps),'-i','-','-filter_complex',
  '[0:v]fps=30,scale='+width+':'+height+':flags=lanczos,split[a][b];'+
  '[a]palettegen=reserve_transparent=0[p];[b][p]paletteuse=dither=none,split[g][data]',
  '-map','0:v','-vf','scale=960:720:flags=lanczos',
  '-c:v','libx264','-crf','14','-pix_fmt','yuv420p','-movflags','+faststart','velocity9x.mp4',
  '-map','0:v','-vf',"select=eq(n\\,94),scale=640:480:flags=lanczos",'-frames:v','1','velocity9x.png',
  '-map','[g]','-loop','0','velocity9x.gif',
  '-map','[data]','-f','rawvideo','-pix_fmt','pal8','pipe:1'
],{cwd:fileURLToPath(new URL('.',import.meta.url)),stdio:['pipe','pipe','inherit']});
const chunks = [];
ff.stdout.on('data',chunk=>chunks.push(chunk));
const done = once(ff,'close');
for(let i=0;i<2*fps;i++) {
  if (!ff.stdin.write(Buffer.from(render(i/fps)))) await once(ff.stdin,'drain');
}
ff.stdin.end();
const [status] = await done;
if (status!==0) throw new Error('FFmpeg failed');

// Measure independent frames with (length,index) pairs. A zero ends the
// scanline and implies black to the right. Verify the samples round-trip.
const data = Buffer.concat(chunks);
const area = width*height, stride = area+1024;
assert.equal(data.length,count*stride);
const palette = data.subarray(area,stride);
const black = data[0];
assert.equal(palette.readUInt32LE(4*black)&0xffffff,0);
let bytes = palette.length+4*(count+1);
for (let pos=0;pos<data.length;pos+=stride) {
  assert.ok(palette.equals(data.subarray(pos+area,pos+stride)));
  const frame = data.subarray(pos,pos+area);
  const runs = [];
  for(let y=0;y<area;y+=width) {
    let end=y+width;
    while(end>y && frame[end-1]===black) end--;
    for(let i=y;i<end;) {
      let n=1;
      while(n<255 && i+n<end && frame[i+n]===frame[i]) n++;
      runs.push(n,frame[i]);
      i+=n;
    }
    runs.push(0);
  }
  const packed=Buffer.from(runs), decoded=Buffer.alloc(area,black);
  let p=0;
  for(let y=0;y<area;y+=width) {
    let x=y;
    while(packed[p]!==0) {
      const length=packed[p++];
      assert.ok(x+length<=y+width);
      decoded.fill(packed[p++],x,x+length);
      x+=length;
    }
    p++;
  }
  assert.equal(p,packed.length);
  assert.ok(frame.equals(decoded));
  bytes+=packed.length;
}
console.log(count,'frames verified,',bytes,'bytes including palette and offsets');
