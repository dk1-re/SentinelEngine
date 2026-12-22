// Rebuild the original Kestrel quadruped from physical parts. No npm packages.
import fs from 'node:fs';
import {fileURLToPath} from 'node:url';
const target=fileURLToPath(new URL('../assets/relay07/front/kestrel.glb',import.meta.url));
const add=(a,b)=>a.map((x,i)=>x+b[i]);
const sub=(a,b)=>a.map((x,i)=>x-b[i]);
const cross=([a,b,c],[d,e,f])=>[b*f-c*e,c*d-a*f,a*e-b*d];
const unit=v=>v.map(x=>x/Math.hypot(...v));
const lerp=(a,b,w)=>a.map((x,i)=>x+(b[i]-x)*w);
const nodes=[],bind=[],parts=[],materials=[],animations=[],views=[],accessors=[],chunks=[];
let offset=0;
function joint(name,p,parent=-1){
  const index=nodes.length;
  nodes.push({name,translation:parent<0?p:sub(p,bind[parent])});
  bind.push(p);
  if(parent>=0) (nodes[parent].children??=[]).push(index);
  return index;
}
function material(name,color,metal,roughness,glow=0) {
  const rgb=[16,8,0].map(n=>(((color>>n)&255)/255)**2.2);
  materials.push({name,pbrMetallicRoughness:{baseColorFactor:[...rgb,1],
    metallicFactor:metal,roughnessFactor:roughness},emissiveFactor:rgb.map(x=>x*glow)});
  parts.push({pos:[],normal:[],ids:[],weights:[],indices:[]});
  return parts.length-1;
}
const paint=material('Hull',0xcfe2e9,.46,.3),dark=material('Carbide',0x1a293b,.7,.38),
 trim=material('Steel',0x647e97,.88,.23),teal=material('Team',0x05c7c2,.41,.25),
 glow=material('Optics',0x52ffed,.08,.19,1),gold=material('Warning',0xff982c,.49,.31),
 black=material('Rubber',0x111c28,.06,.81),glass=material('Visor',0x0b405c,.69,.125);
function face(points,m,b,influence) {
  const f=parts[m],base=f.pos.length/3;
  const n=unit(cross(sub(points[1],points[0]),sub(points[2],points[0])));
  for(const p of points) {
    const second=influence?influence(p):[0,0];
    f.pos.push(...p); f.normal.push(...n); f.ids.push(b,second[0],0,0);
    f.weights.push(1-second[1],second[1],0,0);
  }
  for(let i=2;i<points.length;i++) f.indices.push(base,base+i-1,base+i);
}
// Extrude a chamfered rectangular outline along its local Y axis.
function part(p,sz,m,b,cut=.19,taper=1,axis=[0,1,0],influence) {
  let v=unit(axis),u=unit(cross(v,Math.abs(v[2])>.94?[0,1,0]:[0,0,1])),w=cross(u,v);
  const [x,y,z]=sz.map(n=>n/2),cx=cut*Math.min(x,z);
  const ring=cut?[[x-cx,z],[-x+cx,z],[-x,z-cx],[-x,-z+cx],[-x+cx,-z],[x-cx,-z],[x,-z+cx],[x,z-cx]]:
                [[x,z],[-x,z],[-x,-z],[x,-z]];
  const at=(s,t)=>ring.map(([a,c])=>p.map((q,i)=>q+u[i]*a*t+v[i]*s*y+w[i]*c*t));
  const lo=at(-1,1),hi=at(1,taper);
  face(lo,m,b,influence); face([...hi].reverse(),m,b,influence);
  for(let i=0;i<lo.length;i++){
    const j=(i+1)%lo.length;
    face([lo[i],hi[i],hi[j],lo[j]],m,b,influence);
  }
}
function beam(a,b,width,depth,m,j,taper=1,c=.28,influence) {
  const v=sub(b,a);
  part(lerp(a,b,.5),[width,Math.hypot(...v),depth],m,j,c,taper,v,influence);
}
const body=joint('Chassis',[0,.57,0]);
const tower=joint('Turret',[0,.83,0],body);
const mount=joint('Cannon',[.29,1.04,0],tower);
const legs=[];
part([0,.55,0],[1.04,.30,.79],dark,body,.41,.78);
part([0,.64,0],[1.01,.16,.84],trim,body,.36,1.04);
part([-.03,.76,0],[.79,.10,.70],teal,body,.52,.89);
part([0,.825,0],[.66,.10,.65],black,body,.61);
part([-.04,.97,0],[.97,.27,.82],dark,tower,.45,.99);
part([-.09,1.14,0],[.99,.19,.83],paint,tower,.42,.79);
part([.34,1.075,0],[.25,.22,.60],glass,tower,.25,.84);
part([.47,1.08,0],[.052,.072,.405],glow,tower,.45,.76);
part([-.08,1.246,0],[.70,.034,.255],teal,tower,.25);
part([-.06,1.269,0],[.40,.023,.068],glow,tower,0);
for(let s of [-1,1]){
  part([-.19,.93,s*.435],[.66,.23,.18],paint,tower,.37,.93);
  part([-.32,1.054,s*.433],[.094,.033,.17],gold,tower,0);
  for(let i=0;i<3;++i)part([-.28+i*.105,1.226,s*.236],[.055,.026,.119],dark,tower,0);
  part([-.455,1.01,s*.287],[.31,.39,.23],teal,tower,.36,.9);
  part([-.61,1.01,s*.289],[.067,.22,.145],black,tower);
  part([-.65,1.05,s*.289],[.02,.052,.127],glow,tower,0);
  beam([.22,1.024,s*.36],[.96,1.024,s*.36],.14,.13,trim,mount,.84,.49);
  beam([.22,1.024,s*.36],[.595,1.024,s*.36],.201,.187,dark,mount,1,.43);
  beam([.31,1.024,s*.36],[.49,1.024,s*.36],.204,.194,paint,mount,1,.41);
  beam([.87,1.024,s*.36],[1.08,1.024,s*.36],.17,.155,dark,mount,1,.48);
  beam([.92,1.024,s*.36],[.968,1.024,s*.36],.18,.163,gold,mount,1,.48);
  beam([1.074,1.024,s*.36],[1.093,1.024,s*.36],.113,.102,glow,mount,1,.49);
  part([-.44,1.344,s*.289],[.031,.33,.031],trim,tower,0);
  part([-.44,1.52,s*.289],[.053,.068,.053],glow,tower);
}
for (let x of [-1,1]) for (let z of [-1,1]){
  let a=[x*.31,.57,z*.28], b=[x*.56,.61,z*.595], c=[x*.715,.147,z*.731];
  const upper=joint('Arm'+legs.length,a,body);
  const knee=joint('Knee'+legs.length,b,upper);
  const foot=joint('Foot'+legs.length,c,knee);
  legs.push({upper,knee,foot,x,z});
  beam(a,b,.22,.22,trim,upper);
  part(b,[.34,.27,.33],dark,knee,.57,.9);
  part(add(b,[0,.115,0]),[.348,.11,.34],paint,knee,.56,.85);
  part(add(b,[0,.184,0]),[.156,.025,.17],teal,knee,.59);
  beam(b,c,.19,.20,black,knee,.82,.33,p=>[foot,Math.min(.45,Math.max(0,(.36-p[1])*1.8))]);
  beam(add(b,[0,-.015,.049*z]),add(c,[0,.10,.08*z]),.31,.224,paint,knee,.75);
  beam(add(b,[0,-.047,.165*z]),add(c,[0,.17,.18*z]),.124,.027,teal,knee,.66);
  part(c,[.33,.16,.33],trim,foot,.34,.82);
  part(add(c,[x*.054,-.07,z*.058]),[.47,.151,.43],black,foot,.41,.83);
  part(add(c,[x*.056,.013,z*.06]),[.424,.075,.385],teal,foot,.35,.8);
  part(add(c,[x*.064,.052,z*.205]),[.185,.045,.069],gold,foot,0);
}
function acc(values,componentType,type,bounds=false,target){
  const count={SCALAR:1,VEC3:3,VEC4:4,MAT4:16}[type];
  const klass=componentType===5126?Float32Array:Uint16Array;
  const array=new klass(values),data=Buffer.from(array.buffer);
  const index=views.length;
  views.push({buffer:0,byteOffset:offset,byteLength:data.length,target});
  const pad=(-data.length)&3;
  chunks.push(data,Buffer.alloc(pad)); offset+=data.length+pad;
  const desc={bufferView:index,componentType,count:values.length/count,type};
  if(bounds){
    const cols=Array.from({length:count},(_,i)=>array.filter((_,j)=>j%count===i));
    desc.min=cols.map(col=>Math.min(...col));desc.max=cols.map(col=>Math.max(...col));
  }
  accessors.push(desc);
  return accessors.length-1;
}
const primitives=parts.map((f,i)=>({attributes:{
  POSITION:acc(f.pos,5126,'VEC3',true,34962),NORMAL:acc(f.normal,5126,'VEC3',false,34962),
  JOINTS_0:acc(f.ids,5123,'VEC4',false,34962),WEIGHTS_0:acc(f.weights,5126,'VEC4',false,34962)},
  indices:acc(f.indices,5123,'SCALAR',false,34963),material:i,mode:4}));
const inverseBindMatrices=acc(bind.flatMap(([x,y,z])=>[1,0,0,0,0,1,0,0,0,0,1,0,-x,-y,-z,1]),5126,'MAT4');
function clip(name,duration,configure) {
  const keys=[0,.25,.5,.75,1];
  const input=acc(keys.map(t=>duration*t),5126,'SCALAR',true),samplers=[],channels=[];
  function rotate(node,axis,angles){
    const output=acc(angles.flatMap(a=>[...unit(axis).map(n=>Math.sin(a/2)*n),Math.cos(a/2)]),5126,'VEC4');
    channels.push({sampler:samplers.length,target:{node,path:'rotation'}});
    samplers.push({input,output,interpolation:'LINEAR'});
  }
  configure(rotate);
  animations.push({name,samplers,channels});
}
clip('idle',3,r=>{r(tower,[0,1,0],[0,.13,0,-.13,0]);r(mount,[0,0,1],[0,.045,0,-.045,0]);});
clip('walk',.64,r=>{
  for(const {upper,knee,foot,x,z} of legs) {
    const dir=x*z;
    const swing=[0,1,0,-1,0].map(v=>v*dir*z*.35);
    const lift=[1,0,-1,0,1].map(v=>Math.max(0,v*dir)*.49*z);
    r(upper,[0,1,0],swing);
    r(knee,[1,0,0],lift.map(v=>-v));
    r(foot,[1,0,0],lift);
  }
  r(body,[0,0,1],[0,.028,0,-.028,0]);
});
clip('fire',.16,r=>{r(mount,[0,0,1],[0,.24,.11,.03,0]);r(tower,[0,0,1],[0,.09,.035,0,0]);});
clip('dash',.20,r=>{r(body,[0,0,1],[0,-.14,-.14,-.07,0]);for(const leg of legs)r(leg.upper,[0,1,0],[0,-.45,-.4,-.17,0].map(x=>x*leg.z));});
clip('down',.48,r=>{r(body,[1,0,0],[0,.25,.74,1.41,1.57]);r(mount,[0,0,1],[0,-.19,-.46,-.71,-.8]);});
const joints=nodes.map((_,i)=>i);
nodes.push({name:'Kestrel',mesh:0,skin:0});
const doc={asset:{version:'2.0',generator:'Sentinel Engine / Kestrel'},scene:0,
 scenes:[{nodes:[0,nodes.length-1]}],nodes,meshes:[{primitives}],skins:[{joints,inverseBindMatrices,skeleton:0}],
 materials,animations,bufferViews:views,accessors,buffers:[{byteLength:offset}]};
let json=Buffer.from(JSON.stringify(doc));
json=Buffer.concat([json,Buffer.alloc((-json.length)&3,32)]);
const ints=(...n)=>Buffer.from(Uint32Array.from(n).buffer);
const glb=Buffer.concat([ints(0x46546c67,2,28+json.length+offset,json.length,0x4e4f534a),
  json,ints(offset,0x004e4942),...chunks]);
fs.mkdirSync(fileURLToPath(new URL('../assets/relay07/front/',import.meta.url)),{recursive:true});
fs.writeFileSync(target,glb);
console.log('Exported',glb.length,'bytes,',joints.length,'joints,',parts.reduce((n,f)=>n+f.indices.length/3,0),'triangles');
