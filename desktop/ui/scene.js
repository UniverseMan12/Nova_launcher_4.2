// The living background: Season 4 key art drawn by one WebGL shader, with
// parallax, embers, a "snap" dissolve between game modes and freefall wind
// while a session starts. Falls back to a still image when WebGL is missing.
const SCENES = {
  classic:  { art: 'art/season4-showdown.jpg', focus: [.56,.47], anchor: [.74,.46], zoom: 1.06, tint: [1.05,.86,1.12], grade: .12, glow: [.60,.30, 1,.45,.62], glowPower: .20, blobs: [.40,.55,.24, .62,.36,.24, .92,.62,.16], fx: 0, ember: [1,.62,.34] },
  thanos:   { art: 'thanos.png',               focus: [.60,.46], anchor: [.72,.50], zoom: 1.12, tint: [.86,.70,1.25], grade: .34, glow: [.44,.42, 1,.80,.38], glowPower: .55, blobs: [.60,.55,.30, .46,.44,.16, .60,.22,.14], fx: 1, ember: [1,.78,.36] },
  infinity: { art: 'thanos.png',               focus: [.50,.40], anchor: [.70,.44], zoom: 1.55, tint: [.72,.42,1.30], grade: .62, glow: [.44,.42, .86,.42,1], glowPower: .75, blobs: [.60,.55,.30, .46,.44,.16, .60,.22,.14], fx: 2, ember: [.80,.46,1] },
  rift:     { art: 'art/hop-rocks.jpg',        focus: [.48,.53], anchor: [.74,.52], zoom: 1.34, tint: [.86,.90,1.18], grade: .10, glow: [.49,.53, .50,.72,1], glowPower: .45, blobs: [.48,.52,.17, .20,.80,.20, .80,.80,.20], fx: 3, ember: [.62,.80,1] }
};

const VERTEX = `#version 300 es
in vec2 position; out vec2 p;
void main(){ p = position*.5+.5; gl_Position = vec4(position,0.,1.); }`;

const FRAGMENT = `#version 300 es
precision highp float;
in vec2 p; out vec4 color;
uniform sampler2D artA, artB;
uniform vec2 viewport, mouse, sizeA, sizeB;
uniform float time, progress, fall, shift, intro;
uniform vec4 placeA, placeB;            // focus.xy, anchor.xy
uniform vec4 lookA, lookB;              // zoom, grade, glow power, effect
uniform vec3 tintA, tintB, glowColorA, glowColorB, ember;
uniform vec2 glowA, glowB;
uniform vec3 blobsA[3], blobsB[3];

float hash(vec2 v){ v=fract(v*vec2(123.34,456.21)); v+=dot(v,v+45.32); return fract(v.x*v.y); }
float noise(vec2 v){ vec2 i=floor(v), f=fract(v); f=f*f*(3.-2.*f);
  return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+1.),f.x),f.y); }
float fbm(vec2 v){ float s=0., a=.5; for(int i=0;i<4;i++){ s+=a*noise(v); v=v*2.03+17.; a*=.5; } return s; }

vec3 scene(sampler2D art, vec2 size, vec4 place, vec4 look, vec3 tint, vec2 glowAt, vec3 glowColor, vec3 blobs[3], vec2 push){
  float view=viewport.x/viewport.y, image=size.x/size.y;
  vec2 cover = view<image ? vec2(view/image,1.) : vec2(1.,image/view);
  float zoom = look.x + .018*sin(time*.13) + fall*.07 + intro*.35;
  vec2 screen = vec2(p.x,1.-p.y);
  vec2 drift = vec2(sin(time*.11),cos(time*.09))*.004;
  drift += fall*vec2(noise(vec2(time*7.,1.))-.5,noise(vec2(3.,time*7.))-.5)*.006;
  vec2 uv = place.xy + (screen-place.zw-vec2(shift,0.))*cover/zoom + drift + push;
  float depth=0.;
  for(int i=0;i<3;i++){ vec2 d=(uv-blobs[i].xy)*vec2(image,1.)*.72; depth=max(depth,1.-smoothstep(.2,1.25,length(d)/blobs[i].z)); }
  uv -= mouse*(depth-.35)*.022;
  vec3 c = texture(art,uv).rgb;
  float luma=dot(c,vec3(.3,.55,.15));
  c = mix(c*tint, luma*tint*1.18, look.y);
  vec2 g=(uv-glowAt)*vec2(image,1.); float r=length(g), a=atan(g.y,g.x);
  float pulse=.78+.22*sin(time*1.4);
  float rays=pow(.5+.5*noise(vec2(a*5.+time*.12,time*.16)),3.)*exp(-r*2.6);
  vec3 light=glowColor;
  if(look.w>.5 && look.w<2.5) light=mix(glowColor,.55+.45*cos(6.283*(a*.32+vec3(.0,.33,.67))+time*.25),.45);
  c += light*look.z*pulse*(exp(-r*7.)*.7+rays*.9);
  if(look.w<.5){                         // Season 4: a comet now and then
    float cycle=time/7.5, id=floor(cycle), t=fract(cycle)*3.2;
    vec2 from=vec2(.55+.5*hash(vec2(id,2.)),-.08), dir=normalize(vec2(-.8,.52));
    vec2 q=screen-(from+dir*t*.55); q.x*=view; vec2 dv=normalize(dir*vec2(view,1.));
    float along=-dot(q,dv), side=abs(dot(q,vec2(-dv.y,dv.x)));
    float trail=step(0.,along)*exp(-along*6.5)*exp(-side*mix(420.,130.,clamp(along*4.,0.,1.)));
    float head=exp(-dot(q,q)*5200.);
    c+=(vec3(1.,.62,.34)*trail+vec3(1.,.93,.8)*head*1.3)*(1.-smoothstep(1.2,2.,t));
  }
  if(look.w>1.5 && look.w<2.5){          // Showdown: the storm closes in
    vec2 s=(screen-vec2(.68,.45))*vec2(view,1.); float ring=length(s);
    float cloud=fbm(vec2(atan(s.y,s.x)*2.2+time*.10,ring*3.-time*.16));
    float wall=smoothstep(.42,1.02,ring+cloud*.42-.16);
    c=mix(c,mix(vec3(.13,.03,.26),vec3(.62,.24,.92),cloud*cloud*1.5),wall*.82);
    c+=vec3(.75,.5,1.)*wall*pow(noise(vec2(floor(time*9.),4.)),18.)*.9;
  }
  return c;
}
void main(){
  float view=viewport.x/viewport.y;
  vec3 c;
  if(progress>=1.) c=scene(artB,sizeB,placeB,lookB,tintB,glowB,glowColorB,blobsB,vec2(0.));
  else {
    // The snap: dust eats the old scene from the character outwards.
    float field=fbm(p*vec2(view,1.)*5.5)*.62+noise(p*vec2(view,1.)*70.)*.10+(1.-p.x)*.42;
    float edge=field-progress*1.32+.10;
    if(edge<0.) c=scene(artB,sizeB,placeB,lookB,tintB,glowB,glowColorB,blobsB,vec2(0.));
    else c=scene(artA,sizeA,placeA,lookA,tintA,glowA,glowColorA,blobsA,vec2(-1.,.5)*.05*exp(-edge*18.)*noise(p*90.));
    float burn=exp(-abs(edge)*34.)*smoothstep(0.,.08,progress)*(1.-smoothstep(.9,1.,progress));
    c+=ember*burn*1.5+burn*burn*.5;
  }
  if(fall>.001){                         // comic speed lines, like the Season 4 art
    vec2 q=(p-vec2(.70,.52))*vec2(view,1.); float r=length(q), a=atan(q.y,q.x)*22.;
    for(int i=0;i<2;i++){ float k=float(i); float cell=floor(a+k*7.3), h=hash(vec2(cell,k+1.));
      float line=smoothstep(.5,.0,abs(fract(a+k*7.3)-.5)/(.10+h*.22));
      float flow=fract(h*7.+time*(.9+h*1.3)-r*.75);
      c+=vec3(1.,.95,1.)*line*step(.62,h)*smoothstep(.72,1.,flow)*smoothstep(.30,.95,r)*fall*.42; }
  }
  color=vec4(c,1.);
}`;

// Embers never touch the CPU after setup: position is a function of time.
const EMBER_VERTEX = `#version 300 es
in vec4 seed; uniform vec2 viewport, mouse; uniform float time, fall, burst, ratio;
out float glow; out float warm;
void main(){
  float speed=mix(.018,.05,seed.z)*(1.+burst*2.);
  float y=fract(seed.y+time*speed+fall*time*(.35+seed.z*.5));
  float x=fract(seed.x+sin(time*.3+seed.w*20.)*.018-burst*seed.z*.12-time*.004);
  vec2 at=vec2(x,y)*2.-1.; at+=mouse*vec2(-1.,1.)*seed.z*.05;
  gl_Position=vec4(at,0.,1.);
  gl_PointSize=(1.2+pow(seed.w,6.)*7.*(.4+seed.z)+burst*2.2)*ratio;
  glow=(.22+.78*pow(.5+.5*sin(time*(1.+seed.z*2.)+seed.w*40.),2.))*smoothstep(0.,.12,y)*smoothstep(1.,.72,y)*(.55+burst*.45);
  warm=seed.z;
}`;
const EMBER_FRAGMENT = `#version 300 es
precision mediump float; in float glow; in float warm; uniform vec3 ember; out vec4 color;
void main(){ float r=length(gl_PointCoord-.5)*2.; float a=smoothstep(1.,.1,r)*glow; color=vec4(mix(ember,vec3(1.),warm*.35)*a,a); }`;

function program(gl, vertex, fragment) {
  const result = gl.createProgram();
  for (const [type, source] of [[gl.VERTEX_SHADER, vertex], [gl.FRAGMENT_SHADER, fragment]]) {
    const shader = gl.createShader(type);
    gl.shaderSource(shader, source); gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(shader));
    gl.attachShader(result, shader);
  }
  gl.linkProgram(result);
  if (!gl.getProgramParameter(result, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(result));
  const cache = new Map();
  return { id: result, at: name => { if (!cache.has(name)) cache.set(name, gl.getUniformLocation(result, name)); return cache.get(name); } };
}
const ease = value => value < .5 ? 4*value**3 : 1 - (-2*value + 2)**3 / 2;

export function createScene(canvas) {
  const calm = matchMedia('(prefers-reduced-motion: reduce)');
  const still = { show(name) { canvas.parentElement.dataset.fallback = name; }, fall() {}, shift() {}, rest() {}, get mode() { return 'still'; } };
  let gl;
  try { gl = canvas.getContext('webgl2', { alpha: false, antialias: false, powerPreference: 'low-power' }); } catch {}
  if (!gl) { canvas.hidden = true; return still; }
  // Without a graphics card every pixel is drawn by the CPU that also runs the page.
  const info = gl.getExtension('WEBGL_debug_renderer_info');
  const software = /swiftshader|basic render|llvmpipe|warp/i.test(String(gl.getParameter(info ? info.UNMASKED_RENDERER_WEBGL : gl.RENDERER)));
  let main, dust;
  const COUNT = 420;
  const textures = new Map();
  let current = null, previous = null, started = 0, duration = 1500;
  let fall = 0, fallTarget = 0, shift = 0, shiftTarget = 0, burst = 0;
  let intro = calm.matches ? 0 : 1, resting = false, lost = false, frame = 0;
  let quality = software ? .4 : 1, slow = 0, last = 0, clock = 0;
  const mouse = [0, 0], aim = [0, 0];

  function build() {
    main = program(gl, VERTEX, FRAGMENT); dust = program(gl, EMBER_VERTEX, EMBER_FRAGMENT);
    main.vao = gl.createVertexArray(); gl.bindVertexArray(main.vao);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1,-1, 3,-1, -1,3]), gl.STATIC_DRAW);
    let slot = gl.getAttribLocation(main.id, 'position'); gl.enableVertexAttribArray(slot); gl.vertexAttribPointer(slot, 2, gl.FLOAT, false, 0, 0);
    dust.vao = gl.createVertexArray(); gl.bindVertexArray(dust.vao);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, Float32Array.from({ length: COUNT*4 }, Math.random), gl.STATIC_DRAW);
    slot = gl.getAttribLocation(dust.id, 'seed'); gl.enableVertexAttribArray(slot); gl.vertexAttribPointer(slot, 4, gl.FLOAT, false, 0, 0);
  }
  function load(art) {
    if (textures.has(art)) return textures.get(art).ready;
    const entry = { size: [1, 1], texture: null };
    textures.set(art, entry);
    entry.ready = new Promise(resolve => {
      const image = new Image();
      image.onload = () => {
        entry.texture = gl.createTexture(); entry.size = [image.naturalWidth, image.naturalHeight];
        gl.bindTexture(gl.TEXTURE_2D, entry.texture);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, image);
        gl.generateMipmap(gl.TEXTURE_2D);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.MIRRORED_REPEAT);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.MIRRORED_REPEAT);
        resolve(true);
      };
      image.onerror = () => { textures.delete(art); resolve(false); };
      image.src = art;
    });
    return entry.ready;
  }
  function bind(letter, scene, unit) {
    const entry = textures.get(scene.art), u = name => main.at(name + letter);
    gl.activeTexture(gl.TEXTURE0 + unit); gl.bindTexture(gl.TEXTURE_2D, entry.texture); gl.uniform1i(u('art'), unit);
    gl.uniform2fv(u('size'), entry.size); gl.uniform4f(u('place'), ...scene.focus, ...scene.anchor);
    gl.uniform4f(u('look'), scene.zoom, scene.grade, scene.glowPower, scene.fx); gl.uniform3fv(u('tint'), scene.tint);
    gl.uniform2f(u('glow'), scene.glow[0], scene.glow[1]); gl.uniform3f(u('glowColor'), ...scene.glow.slice(2));
    gl.uniform3fv(main.at(`blobs${letter}[0]`), scene.blobs);
  }
  function draw(now) {
    frame = 0;
    if (lost || !current) return;
    const moving = !calm.matches, waited = (now - last)/1000 || 0, delta = Math.min(.1, waited); last = now;
    if (moving) clock += delta;
    const progress = moving && previous ? Math.min(1, (now - started)/duration) : 1;
    if (progress === 1) previous = null;
    const follow = moving ? 1 - Math.exp(-delta*4) : 1;
    fall += ((moving ? fallTarget : 0) - fall)*follow*.5; shift += (shiftTarget - shift)*follow;
    burst += ((previous ? 1 : 0) - burst)*follow; intro = moving ? intro*Math.exp(-delta*2.6) : 0;
    for (const axis of [0,1]) mouse[axis] += ((moving ? aim[axis] : 0) - mouse[axis])*follow;
    // Slow GPUs get fewer pixels instead of a stuttering launcher, sooner the slower they are.
    if (moving && !document.hidden) { slow = waited > .034 ? slow + Math.min(6, waited/.034) : Math.max(0, slow - 1); if (slow > 24 && quality > .4) { quality -= .2; slow = 0; } }
    const ratio = Math.min(devicePixelRatio || 1, 1.5)*quality;
    const width = Math.max(1, Math.round(innerWidth*ratio)), height = Math.max(1, Math.round(innerHeight*ratio));
    if (canvas.width !== width || canvas.height !== height) { canvas.width = width; canvas.height = height; }
    gl.viewport(0, 0, width, height); gl.disable(gl.BLEND);
    gl.useProgram(main.id); gl.bindVertexArray(main.vao);
    bind('A', previous || current, 0); bind('B', current, 1);
    gl.uniform2f(main.at('viewport'), width, height); gl.uniform2fv(main.at('mouse'), mouse);
    gl.uniform1f(main.at('time'), clock); gl.uniform1f(main.at('progress'), previous ? ease(progress) : 1);
    gl.uniform1f(main.at('fall'), fall); gl.uniform1f(main.at('shift'), shift); gl.uniform1f(main.at('intro'), intro);
    gl.uniform3fv(main.at('ember'), current.ember);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    if (moving) {
      gl.enable(gl.BLEND); gl.blendFunc(gl.ONE, gl.ONE);
      gl.useProgram(dust.id); gl.bindVertexArray(dust.vao);
      gl.uniform2f(dust.at('viewport'), width, height); gl.uniform2fv(dust.at('mouse'), mouse);
      gl.uniform1f(dust.at('time'), clock); gl.uniform1f(dust.at('fall'), fall); gl.uniform1f(dust.at('burst'), burst);
      gl.uniform1f(dust.at('ratio'), ratio); gl.uniform3fv(dust.at('ember'), current.ember);
      gl.drawArrays(gl.POINTS, 0, COUNT);
    }
    canvas.dataset.drawn = String(Number(canvas.dataset.drawn || 0) + 1);
    if (moving && !resting && !document.hidden) schedule(software ? 40 : 0);
  }
  function schedule(pause = 0) {
    if (frame) return;
    frame = 1;
    if (pause) setTimeout(() => requestAnimationFrame(draw), pause); else requestAnimationFrame(draw);
  }
  function wake() { last = performance.now(); schedule(); }

  try { build(); } catch (error) { console.warn('Scene shader unavailable:', error.message); canvas.hidden = true; return still; }
  canvas.addEventListener('webglcontextlost', event => { event.preventDefault(); lost = true; });
  canvas.addEventListener('webglcontextrestored', async () => {
    const names = [...textures.keys()]; textures.clear(); build(); await Promise.all(names.map(load)); lost = false; previous = null; wake();
  });
  addEventListener('pointermove', event => { aim[0] = event.clientX/innerWidth*2 - 1; aim[1] = event.clientY/innerHeight*2 - 1; }, { passive: true });
  addEventListener('resize', wake);
  document.addEventListener('visibilitychange', wake);
  calm.addEventListener('change', wake);
  // Decode every mode up front so the first snap never waits for an image.
  let wanted;
  return {
    async show(name) {
      const scene = SCENES[name]; wanted = scene;
      const ready = await load(scene.art);
      if (!ready || wanted !== scene || current === scene) return;
      previous = current; current = scene; started = performance.now(); wake();
      if (!previous) setTimeout(() => Object.values(SCENES).forEach(item => load(item.art)), 400);
    },
    fall(value) { fallTarget = value; wake(); },
    shift(value) { shiftTarget = value; wake(); },
    // While Fortnite is running the GPU belongs to the game.
    rest(value) { if (resting === value) return; resting = value; wake(); },
    get mode() { return calm.matches ? 'calm' : resting ? 'resting' : 'live'; }
  };
}
