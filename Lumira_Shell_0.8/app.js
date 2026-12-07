/* Lúmira Shell 0.8 — Offline desktop UI prototype.
   This is a browser simulation, not an OS or a hardware interface.
   Data is local to the browser origin and may not persist in private mode.
*/
(() => {
  'use strict';

  const glyphs = {
    search:'<circle cx="10.7" cy="10.7" r="6.8"/><path d="m16 16 5 5"/>',
    folder:'<path d="M3 7a2 2 0 0 1 2-2h5l2 2h7a2 2 0 0 1 2 2v10H3z"/>',
    'folder-plus':'<path d="M3 7a2 2 0 0 1 2-2h5l2 2h7a2 2 0 0 1 2 2v10H3z"/><path d="M12 12v6m-3-3h6"/>',
    file:'<path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8zM14 2v6h6"/>',
    'file-plus':'<path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8zM14 2v6h6M9 15h6m-3-3v6"/>',
    'file-text':'<path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8zM14 2v6h6M8 13h8M8 17h8"/>',
    code:'<path d="m8 7-5 5 5 5m8-10 5 5-5 5m-3-15-2 20"/>',
    terminal:'<rect x="2" y="3" width="20" height="18" rx="2"/><path d="m6 9 4 3-4 3m7 0h5"/>',
    'hard-drive':'<rect x="2" y="5" width="20" height="14" rx="2"/><path d="M2 13h20M6 16h.01M10 16h.01"/>',
    'layout-grid':'<rect x="3" y="3" width="7" height="7" rx="1"/><rect x="14" y="3" width="7" height="7" rx="1"/><rect x="3" y="14" width="7" height="7" rx="1"/><rect x="14" y="14" width="7" height="7" rx="1"/>',
    settings:'<path d="M4 7h10m4 0h2M4 17h2m4 0h10"/><circle cx="16" cy="7" r="2"/><circle cx="8" cy="17" r="2"/>',
    sliders:'<path d="M4 7h15M4 17h15"/><circle cx="10" cy="7" r="2"/><circle cx="16" cy="17" r="2"/>',
    activity:'<path d="M2 12h5l3-8 4 16 3-8h5"/>',
    globe:'<circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3c6 5 6 13 0 18M12 3c-6 5-6 13 0 18"/>',
    image:'<rect x="3" y="3" width="18" height="18" rx="2"/><circle cx="8.5" cy="8.5" r="1.5"/><path d="m21 17-5-6L5 21"/>',
    cpu:'<rect x="5" y="5" width="14" height="14" rx="2"/><path d="M9 9h6v6H9zM9 2v3m6-3v3M9 19v3m6-3v3M2 9h3m-3 6h3m14-6h3m-3 6h3"/>',
    memory:'<rect x="2" y="7" width="20" height="10" rx="2"/><path d="M6 10h3v4H6zm6 0h3v4h-3zm6 0h1v4h-1z"/>',
    gpu:'<rect x="2" y="5" width="20" height="14" rx="2"/><circle cx="10" cy="12" r="4"/><path d="M22 9h2m-2 5h2"/>',
    wifi:'<path d="M2 9a15 15 0 0 1 20 0M5 12a10 10 0 0 1 14 0M8.5 15.5a5 5 0 0 1 7 0M12 19h.01"/>',
    volume:'<path d="m11 5-5 4H3v6h3l5 4V5Zm5 4a5 5 0 0 1 0 6m2-9a9 9 0 0 1 0 12"/>',
    bluetooth:'<path d="m7 7 10 10-5 4V3l5 4L7 17"/>',
    moon:'<path d="M20.5 13a8.7 8.7 0 0 1-9.5-9.5A9 9 0 1 0 20.5 13Z"/>',
    sun:'<circle cx="12" cy="12" r="4"/><path d="M12 2v2m0 16v2M4.9 4.9l1.4 1.4m11.4 11.4 1.4 1.4M2 12h2m16 0h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/>',
    'chevron-left':'<path d="m15 18-6-6 6-6"/>','chevron-right':'<path d="m9 18 6-6-6-6"/>',
    'arrow-up':'<path d="M12 20V4m-7 7 7-7 7 7"/>','arrow-left':'<path d="m16 6-6 6 6 6M10 12h11"/>',
    refresh:'<path d="M20 7v5h-5M4 17v-5h5"/><path d="M6 9a7 7 0 0 1 12-2l2 5M4 12l2 5a7 7 0 0 0 12-2"/>',
    'maximize':'<rect x="4" y="4" width="16" height="16" rx="1"/>',minus:'<path d="M5 12h14"/>',x:'<path d="M5 5l14 14M19 5 5 19"/>',
    trash:'<path d="M3 6h18m-2 0-1 14H6L5 6m3 0V4h8v2M10 10v6m4-6v6"/>',
    pencil:'<path d="m3 17-.5 4.5L7 21l13-13-4-4L3 17ZM14 6l4 4"/>',
    save:'<path d="M4 3h14l3 3v15H3V3h1Zm2 0v6h12V3M7 21v-9h10v9"/>',
    copy:'<rect x="8" y="8" width="13" height="13" rx="2"/><path d="M16 8V5a2 2 0 0 0-2-2H5a2 2 0 0 0-2 2v9a2 2 0 0 0 2 2h3"/>',
    check:'<path d="m4 12 5 5L20 6"/>',
    info:'<circle cx="12" cy="12" r="10"/><path d="M12 11v6m0-10h.01"/>',
    calendar:'<rect x="3" y="4" width="18" height="18" rx="2"/><path d="M7 2v5m10-5v5M3 10h18"/>',
    command:'<path d="M9 7V5a2 2 0 1 0-2 2h10a2 2 0 1 0-2-2v14a2 2 0 1 0 2-2H7a2 2 0 1 0 2 2V7Z"/>',
    lock:'<rect x="4" y="10" width="16" height="11" rx="2"/><path d="M8 10V7a4 4 0 0 1 8 0v3"/>',
    'external':'<path d="M13 4h7v7M20 4l-10 10M19 14v5a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2h5"/>',
    users:'<circle cx="9" cy="8" r="3"/><path d="M3 20v-2a6 6 0 0 1 12 0v2M16 5a3 3 0 0 1 0 6M18 15a5 5 0 0 1 3 5"/>',
    package:'<path d="m12 2 9 5v10l-9 5-9-5V7l9-5Zm-9 5 9 5 9-5M12 12v10"/>',
    key:'<circle cx="8" cy="15" r="4"/><path d="m11 12 9-9m-3 0h3v3M14 6l4 4"/>',
    laptop:'<rect x="4" y="3" width="16" height="13" rx="1"/><path d="M2 21h20l-2-4H4l-2 4Z"/>',
    server:'<rect x="3" y="3" width="18" height="7" rx="1"/><rect x="3" y="14" width="18" height="7" rx="1"/><path d="M7 7h.01M7 18h.01"/>',
    logout:'<path d="M10 3H5a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h5M14 7l5 5-5 5m5-5H8"/>',
    shield:'<path d="m12 2 8 4v6c0 5-3.5 8.5-8 10-4.5-1.5-8-5-8-10V6l8-4Z"/><path d="m8 12 3 3 5-5"/>'
  };
  const $=id=>document.getElementById(id);
  const ico=(name)=>`<svg class="ico" viewBox="0 0 24 24" aria-hidden="true" focusable="false">${glyphs[name]||glyphs.file}</svg>`;
  const esc=s=>String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
  const pad=n=>String(n).padStart(2,'0');
  const system=$('shell'), layer=$('window-layer');
  const apps=[
    {id:'explorer',name:'Explorador',sub:'Archivos y unidades',icon:'folder',w:890,h:575},
    {id:'terminal',name:'Terminal',sub:'Consola de comandos',icon:'terminal',w:735,h:490},
    {id:'editor',name:'Editor',sub:'Documentos y código',icon:'file-text',w:755,h:560},
    {id:'performance',name:'Procesos',sub:'Uso de recursos',icon:'activity',w:790,h:590},
    {id:'disks',name:'Discos',sub:'Volúmenes y particiones',icon:'hard-drive',w:700,h:555},
    {id:'gallery',name:'Imágenes',sub:'Fondos y recursos',icon:'image',w:730,h:550},
    {id:'browser',name:'Navegador',sub:'Centro de documentación',icon:'globe',w:770,h:560},
    {id:'settings',name:'Configuración',sub:'Aspecto y escritorio',icon:'settings',w:865,h:625},
    {id:'accounts',name:'Usuarios',sub:'Cuentas y sesiones',icon:'users',w:830,h:610},
    {id:'network',name:'Redes',sub:'Conexiones y adaptadores',icon:'wifi',w:790,h:585},
    {id:'devices',name:'Dispositivos',sub:'Hardware y controladores',icon:'cpu',w:800,h:590},
    {id:'services',name:'Servicios',sub:'Inicio y dependencias',icon:'sliders',w:815,h:585},
    {id:'packages',name:'Aplicaciones',sub:'Paquetes y catálogo',icon:'package',w:820,h:580},
    {id:'security',name:'Seguridad',sub:'Permisos y protección',icon:'shield',w:815,h:590},
    {id:'updates',name:'Actualizaciones',sub:'Versiones y recuperación',icon:'refresh',w:760,h:555},
    {id:'events',name:'Eventos',sub:'Registro del sistema',icon:'file-text',w:835,h:590},
    {id:'system',name:'Información del sistema',sub:'Hardware y arquitectura',icon:'info',w:780,h:590}
  ];
  const appMap=Object.fromEntries(apps.map(a=>[a.id,a]));
  const defaults={theme:'dark',accent:'iris',wallpaper:'default',wallpaperDim:10,tiling:false,desktopIcons:true,reducedMotion:false,density:'comfortable'};
  const accents={iris:'#9aa7fb',violet:'#b3a0ec',azure:'#83bafe',mint:'#86c6c9'};
  const wallpapers={default:'assets/wallpapers/Default.png',twilight:'linear-gradient(120deg,#19243b 0%,#353976 38%,#654f9b 70%,#9b87c2 100%)',graphite:'linear-gradient(125deg,#20283c 0%,#20283c 40%,#37435b 65%,#141d2c 100%)'};
  const load=(key,fallback)=>{try{return JSON.parse(localStorage.getItem('lumira-v08-'+key)??localStorage.getItem('lumira-v07-'+key))??fallback}catch{return fallback}};
  const persist=(key,value)=>{try{localStorage.setItem('lumira-v08-'+key,JSON.stringify(value))}catch{toast('Almacenamiento local no disponible','info')}};
  let prefs={...defaults,...load('prefs',{})}, customWallpaper=null;
  let windows=new Map(), focused=null, zCounter=30, workspace=1, panel=null, overview=false;
  let explorerPath='Inicio', explorerSelected=null, explorerQuery='', explorerSort='name';
  let editorPath='C:\\Users\\Raul\\Documents\\Arquitectura.md', editorDirty=false;
  let settingsTab='appearance', browserUrl='lumira://inicio', terminalCwd='C:\\Users\\Raul\\Projects';
  let termHistory=[],termIndex=0,termLines=[{t:'Lúmira Terminal / 0.8 · Consola de demostración',type:'dim'},{t:'Escribe help para consultar los comandos disponibles.',type:'dim'}];
  let clipboardPath=null,calendarOffset=0,selectedCalendarDate=null,notifications=[{title:'Sesión iniciada',body:'Lúmira Shell está funcionando en modo de demostración.'}];

  function defaultFs(){const r={};const add=(path,kind='folder',content='')=>{r[path]={kind,content,modified:'24/11/2026'}};
    ['C:\\','D:\\','C:\\Lúmira','C:\\Lúmira\\System32','C:\\Lúmira\\Drivers','C:\\Lúmira\\Resources','C:\\Lúmira\\Resources\\Wallpapers','C:\\ProgramFiles','C:\\ProgramData','C:\\Users','C:\\Users\\Raul','C:\\Users\\Raul\\Desktop','C:\\Users\\Raul\\Documents','C:\\Users\\Raul\\Downloads','C:\\Users\\Raul\\Pictures','C:\\Users\\Raul\\Projects','C:\\Users\\Raul\\Projects\\Lúmira','C:\\Recovery','C:\\Temp','D:\\Backups'].forEach(x=>add(x));
    add('C:\\Users\\Raul\\Documents\\Arquitectura.md','text','# Lúmira\n\nKernel híbrido: C23 + MASM.\nFormato de ejecutables: PE32+.\nArchivos: NTFS con unidades C:, D:.\nInterfaz: Lúmira Shell, escritorio modular.\n\n## Principios\n- Black boxes\n- Interfaces pequeñas y estables\n- DRY, KISS y pruebas automatizadas\n');
    add('C:\\Users\\Raul\\Documents\\Notas.txt','text','Escritorio minimalista.\nVentanas flotantes y mosaico.\nPaleta basada en el fondo Default.png.\n');
    add('C:\\Users\\Raul\\Projects\\Lúmira\\README.md','text','# Lúmira\n\nEspecificación preliminar del sistema operativo.\n\nEsta maqueta es una interfaz HTML y no contiene un kernel funcional.\n');
    add('C:\\Users\\Raul\\Projects\\Lúmira\\GUIA_ESTILO_C23.md','text','# Guía de estilo\n\n- C23 y MASM para el núcleo.\n- Interfaces explícitas.\n- Errores documentados.\n- Código legible y modular.\n');
    add('C:\\Lúmira\\Resources\\Wallpapers\\Default.png','image','assets/wallpapers/Default.png');
    add('C:\\Users\\Raul\\Pictures\\Default.png','image','assets/wallpapers/Default.png');
    return r;
  }
  let fs=load('fs',null)||defaultFs();
  const saveFs=()=>persist('fs',fs);
  const roots={'Inicio':'Inicio','Este equipo':'Este equipo','Documentos':'C:\\Users\\Raul\\Documents','Proyectos':'C:\\Users\\Raul\\Projects','Descargas':'C:\\Users\\Raul\\Downloads','Imágenes':'C:\\Users\\Raul\\Pictures','Escritorio':'C:\\Users\\Raul\\Desktop'};
  const normalizePath=raw=>{let p=String(raw).replace(/\//g,'\\').replace(/\\+/g,'\\');if(/^[a-z]:/i.test(p))p=p[0].toUpperCase()+p.slice(1);if(/^[A-Z]:$/i.test(p))p+='\\';if(p.length>3)p=p.replace(/\\$/,'');return p};
  const basename=p=>p.length===3&&p[1]===':'?p:p.split('\\').at(-1);
  const parent=p=>{if(p.length<=3)return 'Este equipo';const i=p.lastIndexOf('\\');return i<=2?p.slice(0,3):p.slice(0,i)};
  const exists=p=>!!fs[normalizePath(p)];
  const children=p=>Object.keys(fs).filter(x=>parent(x)===p);
  const join=(p,n)=>p.endsWith('\\')?p+n:p+'\\'+n;
  const addPath=(p,kind='folder',content='')=>{p=normalizePath(p);if(exists(p))return false;if(!exists(parent(p)))return false;fs[p]={kind,content,modified:new Date().toLocaleDateString('es-ES')};saveFs();return true};
  const deletePath=p=>{p=normalizePath(p);if(p.length<=3||!exists(p))return false;for(const key of Object.keys(fs)){if(key===p||key.startsWith(p+'\\'))delete fs[key]}saveFs();return true};
  const movePath=(from,to,copy=false)=>{from=normalizePath(from);to=normalizePath(to);if(!exists(from)||exists(to)||!exists(parent(to))||from.length<=3||to.startsWith(from+'\\'))return false;const entries=Object.entries(fs).filter(([k])=>k===from||k.startsWith(from+'\\'));for(const [k,v] of entries)fs[to+k.slice(from.length)]={...v};if(!copy)for(const [k] of entries)delete fs[k];saveFs();return true};

  function toast(message,iconName='check'){const d=document.createElement('div');d.className='toast';d.innerHTML=ico(iconName)+`<span>${esc(message)}</span>`;$('toast-stack').append(d);setTimeout(()=>{d.style.opacity='0';d.style.transform='translateY(7px)';d.style.transition='opacity .25s,transform .25s';setTimeout(()=>d.remove(),280)},3200)}
  function notify(title,body){notifications.unshift({title,body});if(notifications.length>20)notifications.pop();toast(title,'info');if(panel==='calendar')renderCalendar()}
  function hydrate(root=document){root.querySelectorAll('[data-icon]').forEach(el=>{el.innerHTML=ico(el.dataset.icon);el.removeAttribute('data-icon')})}
  hydrate();
  function applyPrefs(){system.dataset.theme=prefs.theme;system.dataset.density=prefs.density;system.classList.toggle('reduced-motion',!!prefs.reducedMotion);$('desktop-shortcuts').classList.toggle('hidden',!prefs.desktopIcons);system.style.setProperty('--accent',accents[prefs.accent]||accents.iris);const a=accents[prefs.accent]||accents.iris;const vals=[1,3,5].map(i=>parseInt(a.slice(i,i+2),16));system.style.setProperty('--accent-rgb',vals.join(','));const bg=prefs.wallpaper==='custom'&&customWallpaper?`url("${customWallpaper}")`:(wallpapers[prefs.wallpaper]||wallpapers.default);$('wallpaper').style.backgroundImage=bg.includes('gradient')?bg:`url("${bg}")`;$('wallpaper-dim').style.background=`rgba(5,8,24,${(prefs.wallpaperDim||0)/100})`;$('mode-indicator').textContent=prefs.tiling?'MOSAICO':'FLOTANTE';document.querySelector('[data-control="tiling"]').classList.toggle('on',!!prefs.tiling)}
  function setPref(key,value){prefs[key]=value;persist('prefs',prefs);applyPrefs();if(key==='tiling')arrangeWindows();if(windows.has('settings'))renderSettings(windows.get('settings').el.querySelector('.window-body'));if(key==='tiling')toast(value?'Mosaico activado':'Ventanas flotantes','layout-grid')}
  applyPrefs();

  function closePanels(){panel=null;for(const id of ['launcher','control-panel','calendar-panel','command-panel','context-menu'])$(id).classList.add('hidden');$('dismiss-layer').classList.add('hidden')}
  function openPanel(which){const was=panel===which;closePanels();if(was)return;panel=which;const map={launcher:'launcher',controls:'control-panel',calendar:'calendar-panel',command:'command-panel',context:'context-menu'};$(map[which]).classList.remove('hidden');$('dismiss-layer').classList.remove('hidden');if(which==='launcher'){$('launcher-query').value='';renderLauncher();setTimeout(()=>$('launcher-query').focus(),30)}if(which==='calendar')renderCalendar();if(which==='command'){$('command-input').value='';commandIndex=0;renderCommands();setTimeout(()=>$('command-input').focus(),30)}}
  const togglePanel=which=>openPanel(which);
  $('top-start').onclick=$('start-button').onclick=()=>togglePanel('launcher');$('search-button').onclick=()=>togglePanel('command');$('top-controls').onclick=$('status-button').onclick=()=>togglePanel('controls');$('top-calendar').onclick=$('taskbar-clock').onclick=()=>togglePanel('calendar');$('user-button').onclick=()=>showSessionMenu();
  $('dismiss-layer').onclick=closePanels;
  $('top-overview').onclick=$('overview-button').onclick=()=>showOverview();$('overview-close').onclick=()=>hideOverview();
  $('launcher-lock').onclick=()=>{closePanels();lockScreen()};
  function renderLauncher(){const term=$('launcher-query').value.trim().toLowerCase();let matches=apps.filter(a=>(a.name+' '+a.sub).toLowerCase().includes(term));$('app-total').textContent=matches.length;$('launcher-grid').innerHTML=matches.length?matches.map(a=>`<button class="launcher-app" data-launch="${a.id}"><span class="app-square">${ico(a.icon)}</span><span><strong>${a.name}</strong><small>${a.sub}</small></span></button>`).join(''):'<div class="muted" style="padding:17px">No hay aplicaciones que coincidan.</div>'}
  $('launcher-query').oninput=renderLauncher;$('launcher-query').onkeydown=e=>{if(e.key==='Enter'){const b=$('launcher-grid').querySelector('[data-launch]');if(b)openApp(b.dataset.launch)}};
  function clock(){const d=new Date();$('header-time').textContent=$('clock-time').textContent=d.toLocaleTimeString('es-ES',{hour:'2-digit',minute:'2-digit'});$('header-date').textContent=d.toLocaleDateString('es-ES',{day:'numeric',month:'short'}).toUpperCase().replace('.','');$('clock-date').textContent=d.toLocaleDateString('es-ES')};clock();setInterval(clock,15000);
  function renderCalendar(){const date=new Date();date.setDate(1);date.setMonth(date.getMonth()+calendarOffset);const year=date.getFullYear(),month=date.getMonth();$('calendar-title').textContent=date.toLocaleDateString('es-ES',{month:'long',year:'numeric'}).replace(/^./,s=>s.toUpperCase());const blank=(date.getDay()+6)%7;const len=new Date(year,month+1,0).getDate();let out='';for(let i=0;i<blank;i++)out+='<span></span>';for(let d=1;d<=len;d++){const isToday=d===new Date().getDate()&&month===new Date().getMonth()&&year===new Date().getFullYear();out+=`<button class="${isToday?'today':''} ${selectedCalendarDate===`${year}-${month}-${d}`?'selected':''}" data-day="${d}" title="${d} de ${date.toLocaleDateString('es-ES',{month:'long'})}">${d}</button>`}$('calendar-days').innerHTML=out;$('alert-list').innerHTML=notifications.length?notifications.map(a=>`<div class="alert"><strong>${esc(a.title)}</strong>${esc(a.body)}</div>`).join(''):'<div class="no-alerts">No hay avisos.</div>'}
  $('calendar-prev').onclick=()=>{calendarOffset--;renderCalendar()};$('calendar-next').onclick=()=>{calendarOffset++;renderCalendar()};$('clear-alerts').onclick=()=>{notifications=[];renderCalendar()};
  $('calendar-days').onclick=e=>{const btn=e.target.closest('[data-day]');if(!btn)return;const d=new Date();d.setDate(1);d.setMonth(d.getMonth()+calendarOffset);selectedCalendarDate=`${d.getFullYear()}-${d.getMonth()}-${btn.dataset.day}`;renderCalendar();toast(`Fecha seleccionada: ${btn.dataset.day} de ${d.toLocaleDateString('es-ES',{month:'long'})}`,'calendar')};
  document.querySelectorAll('.control-tile').forEach(b=>b.onclick=()=>{const x=b.dataset.control;if(x==='tiling'){setPref('tiling',!prefs.tiling);return}if(x==='wifi'||x==='bluetooth'){setSysOption(x,!sysOptions[x]);return}b.classList.toggle('on');if(x==='focus'){system.classList.toggle('focus-mode',b.classList.contains('on'));notify(b.classList.contains('on')?'Concentración activada':'Concentración desactivada','Avisos de demostración')}else toast(`${x==='wifi'?'Wi-Fi':'Bluetooth'}: estado simulado`,x==='wifi'?'wifi':'bluetooth')});
  $('brightness').oninput=e=>{$('brightness-output').textContent=e.target.value+'%';$('wallpaper-dim').style.background=`rgba(5,8,24,${(100-Number(e.target.value))/140})`};$('volume').oninput=e=>{$('volume-output').textContent=e.target.value+'%'};
  const commands=[...apps.map(a=>({title:'Abrir '+a.name,sub:a.sub,icon:a.icon,run:()=>openApp(a.id)})),{title:'Alternar mosaico',sub:'Organización automática de ventanas',icon:'layout-grid',run:()=>setPref('tiling',!prefs.tiling)},{title:'Tema claro / oscuro',sub:'Cambiar apariencia',icon:'sun',run:()=>setPref('theme',prefs.theme==='dark'?'light':'dark')},{title:'Vista de tareas',sub:'Mostrar las ventanas abiertas',icon:'layout-grid',run:()=>showOverview()},{title:'Cambiar a espacio 2',sub:'Escritorio virtual',icon:'layout-grid',run:()=>switchWorkspace(2)}];
  let commandIndex=0, commandMatches=[];
  function renderCommands(){const q=$('command-input').value.toLowerCase().trim();commandMatches=commands.filter(x=>(x.title+' '+x.sub).toLowerCase().includes(q));commandIndex=Math.min(commandIndex,Math.max(0,commandMatches.length-1));$('command-results').innerHTML=commandMatches.length?commandMatches.map((c,i)=>`<button class="command-item ${i===commandIndex?'active':''}" data-command="${i}">${ico(c.icon)}<span>${esc(c.title)}</span><small>${esc(c.sub)}</small></button>`).join(''):'<div class="muted" style="padding:18px">No hay coincidencias.</div>'}
  $('command-input').oninput=()=>{commandIndex=0;renderCommands()};$('command-input').onkeydown=e=>{if(e.key==='ArrowDown'||e.key==='ArrowUp'){e.preventDefault();commandIndex=Math.max(0,Math.min(commandMatches.length-1,commandIndex+(e.key==='ArrowDown'?1:-1)));renderCommands()}if(e.key==='Enter'&&commandMatches[commandIndex]){closePanels();commandMatches[commandIndex].run()}};
  $('command-results').onclick=e=>{const b=e.target.closest('[data-command]');if(b){const c=commandMatches[Number(b.dataset.command)];closePanels();c?.run()}};

  function listWindow(){return [...windows.values()].filter(w=>w.space===workspace&&!w.minimized)}
  function workArea(){const d=$('desktop');return {x:9,y:9,w:d.clientWidth-18,h:d.clientHeight-18}}
  function geometryFor(app){const d=$('desktop'),ww=d.clientWidth,hh=d.clientHeight;const w=Math.min(app.w,Math.max(320,ww-26)),h=Math.min(app.h,Math.max(250,hh-26));return{x:Math.max(9,Math.round((ww-w)/2+(windows.size%4)*23-22)),y:Math.max(9,Math.round((hh-h)/2+(windows.size%4)*18-15)),w,h}}
  function styleWindow(w){const g=w.maximized?workArea():w.geom;Object.assign(w.el.style,{left:g.x+'px',top:g.y+'px',width:g.w+'px',height:g.h+'px'});w.el.classList.toggle('maximized',!!w.maximized)}
  function focusWindow(id){const w=windows.get(id);if(!w)return;if(w.space!==workspace)switchWorkspace(w.space);w.minimized=false;w.el.classList.remove('hidden');w.el.style.zIndex=String(++zCounter);focused=id;windows.forEach(x=>x.el.classList.toggle('focused',x.id===id));refreshTaskbar();closePanels()}
  function switchWorkspace(n){workspace=n;document.querySelectorAll('[data-space]').forEach(x=>x.classList.toggle('active',Number(x.dataset.space)===n));windows.forEach(w=>w.el.classList.toggle('hidden',w.space!==workspace||w.minimized));focused=listWindow().at(-1)?.id||null;refreshTaskbar();closePanels();if(prefs.tiling)arrangeWindows();toast('Espacio '+pad(n),'layout-grid')}
  document.querySelectorAll('[data-space]').forEach(b=>b.onclick=()=>switchWorkspace(Number(b.dataset.space)));
  function refreshTaskbar(){$('taskbar-apps').innerHTML=[...windows.values()].map(w=>`<button class="taskbar-app ${w.id===focused&&w.space===workspace&&!w.minimized?'active':''}" data-task="${w.id}" title="${esc(w.app.name)}${w.space!==workspace?' · Espacio '+w.space:''}">${ico(w.app.icon)}<span class="app-label">${esc(w.app.name)}</span></button>`).join('')}
  $('taskbar-apps').onclick=e=>{const b=e.target.closest('[data-task]');if(!b)return;const w=windows.get(b.dataset.task);if(!w)return;if(focused===w.id&&!w.minimized&&w.space===workspace)minimizeWindow(w.id);else focusWindow(w.id)};
  function openApp(id){const app=appMap[id];if(!app)return;hideOverview();closePanels();if(windows.has(id)){focusWindow(id);return}const w={id,app,el:null,geom:geometryFor(app),maximized:false,minimized:false,space:workspace,saved:null};const el=document.createElement('section');el.className='os-window';el.setAttribute('aria-label',app.name);el.dataset.app=id;el.innerHTML=`<div class="window-header"><span class="window-app-icon">${ico(app.icon)}</span><span class="window-heading">${esc(app.name)}</span><span class="window-heading-detail">Lúmira Shell</span><div class="window-controls"><button data-chrome="min" title="Minimizar" aria-label="Minimizar">${ico('minus')}</button><button data-chrome="max" title="Maximizar" aria-label="Maximizar">${ico('maximize')}</button><button class="close" data-chrome="close" title="Cerrar" aria-label="Cerrar">${ico('x')}</button></div></div><div class="window-body"></div><div class="resize-corner" title="Cambiar tamaño"></div>`;w.el=el;windows.set(id,w);layer.append(el);styleWindow(w);attachChrome(w);renderApp(w);focusWindow(id);if(prefs.tiling)arrangeWindows()}
  function closeWindow(id){const w=windows.get(id);if(!w)return;if(id==='editor'&&editorDirty){notify('Cambios pendientes','El editor tenía cambios sin guardar; el contenido no se ha sobrescrito.')}w.el.remove();windows.delete(id);if(focused===id){focused=null;const arr=listWindow();if(arr.length)focusWindow(arr.at(-1).id)}refreshTaskbar();if(prefs.tiling)arrangeWindows()}
  function minimizeWindow(id){const w=windows.get(id);if(!w)return;w.minimized=true;w.el.classList.add('hidden');if(focused===id)focused=null;refreshTaskbar();if(prefs.tiling)arrangeWindows()}
  function maximizeWindow(id){const w=windows.get(id);if(!w)return;w.maximized=!w.maximized;styleWindow(w);focusWindow(id)}
  function arrangeWindows(){if(!prefs.tiling){windows.forEach(w=>{if(w.saved){w.geom=w.saved;w.saved=null;styleWindow(w)}});return}const active=listWindow();if(!active.length)return;const area=workArea(),gap=8,cols=active.length===1?1:active.length<=2?active.length:Math.ceil(Math.sqrt(active.length)),rows=Math.ceil(active.length/cols),cw=(area.w-gap*(cols-1))/cols,ch=(area.h-gap*(rows-1))/rows;active.forEach((w,i)=>{if(!w.saved)w.saved={...w.geom};w.maximized=false;w.geom={x:area.x+(i%cols)*(cw+gap),y:area.y+Math.floor(i/cols)*(ch+gap),w:cw,h:ch};styleWindow(w)})}
  function attachChrome(w){const el=w.el,bar=el.querySelector('.window-header');el.addEventListener('pointerdown',()=>{if(focused!==w.id)focusWindow(w.id)});el.querySelectorAll('[data-chrome]').forEach(b=>b.onclick=e=>{e.stopPropagation();const x=b.dataset.chrome;if(x==='close')closeWindow(w.id);if(x==='min')minimizeWindow(w.id);if(x==='max')maximizeWindow(w.id)});bar.ondblclick=e=>{if(!e.target.closest('button'))maximizeWindow(w.id)};
    // Preserve the exact pointer-to-window offset. Never mix initial pointer
    // coordinates with window geometry; they are different coordinate systems.
    bar.style.touchAction='none';
    bar.addEventListener('pointerdown',e=>{
      if(e.button!==0||e.target.closest('button')||w.maximized||prefs.tiling)return;
      e.preventDefault();
      el.style.animation='none';
      const startPointer={x:e.clientX,y:e.clientY};
      const startGeom={...w.geom};
      let moved=false;
      bar.setPointerCapture(e.pointerId);
      const onMove=ev=>{
        if(ev.pointerId!==e.pointerId)return;
        const dx=ev.clientX-startPointer.x,dy=ev.clientY-startPointer.y;
        if(Math.abs(dx)+Math.abs(dy)>3)moved=true;
        w.geom=LumiraGeometry.move(startGeom,startPointer,{x:ev.clientX,y:ev.clientY},{w:$('desktop').clientWidth,h:$('desktop').clientHeight});
        styleWindow(w);
        const guide=$('snap-guide');
        if(ev.clientX<24||ev.clientX>innerWidth-24||ev.clientY<54){
          guide.classList.remove('hidden');
          guide.style.left=ev.clientY<54?'8px':(ev.clientX<24?'8px':'50%');
          guide.style.width=ev.clientY<54?'calc(100% - 16px)':'calc(50% - 12px)';
        }else guide.classList.add('hidden');
      };
      const onEnd=ev=>{
        if(ev.pointerId!==e.pointerId)return;
        bar.removeEventListener('pointermove',onMove);
        bar.removeEventListener('pointerup',onEnd);
        bar.removeEventListener('pointercancel',onEnd);
        $('snap-guide').classList.add('hidden');
        if(bar.hasPointerCapture(ev.pointerId))bar.releasePointerCapture(ev.pointerId);
        if(!moved||ev.type==='pointercancel')return;
        if(ev.clientY<54)maximizeWindow(w.id);
        else if(ev.clientX<24||ev.clientX>innerWidth-24){
          const area=workArea();
          w.geom={x:ev.clientX<24?area.x:area.x+area.w/2+4,y:area.y,w:area.w/2-4,h:area.h};
          styleWindow(w);
        }
      };
      bar.addEventListener('pointermove',onMove);
      bar.addEventListener('pointerup',onEnd);
      bar.addEventListener('pointercancel',onEnd);
    });
    const handle=el.querySelector('.resize-corner');
    handle.style.touchAction='none';
    handle.addEventListener('pointerdown',e=>{
      if(e.button!==0||w.maximized||prefs.tiling)return;
      e.preventDefault();e.stopPropagation();
      const startPointer={x:e.clientX,y:e.clientY},startGeom={...w.geom};
      handle.setPointerCapture(e.pointerId);
      const onMove=ev=>{
        if(ev.pointerId!==e.pointerId)return;
        w.geom=LumiraGeometry.resize(startGeom,startPointer,{x:ev.clientX,y:ev.clientY},{w:$('desktop').clientWidth,h:$('desktop').clientHeight});
        styleWindow(w);
      };
      const onEnd=ev=>{
        if(ev.pointerId!==e.pointerId)return;
        handle.removeEventListener('pointermove',onMove);
        handle.removeEventListener('pointerup',onEnd);
        handle.removeEventListener('pointercancel',onEnd);
        if(handle.hasPointerCapture(ev.pointerId))handle.releasePointerCapture(ev.pointerId);
      };
      handle.addEventListener('pointermove',onMove);
      handle.addEventListener('pointerup',onEnd);
      handle.addEventListener('pointercancel',onEnd);
    });
  }
  function showOverview(){closePanels();overview=true;$('overview-cards').innerHTML=listWindow().length?listWindow().map(w=>`<button class="overview-card" data-focus="${w.id}">${ico(w.app.icon)}<strong>${esc(w.app.name)}</strong><small>${esc(w.app.sub)}</small></button>`).join(''):'<p style="color:#c1c6da">No hay ventanas abiertas en este espacio.</p>';$('task-overview').classList.remove('hidden')}
  function hideOverview(){overview=false;$('task-overview').classList.add('hidden')}
  $('overview-cards').onclick=e=>{const b=e.target.closest('[data-focus]');if(b){hideOverview();focusWindow(b.dataset.focus)}};
  function renderApp(w){const body=w.el.querySelector('.window-body');({explorer:renderExplorer,terminal:renderTerminal,editor:renderEditor,performance:renderPerformance,disks:renderDisks,gallery:renderGallery,browser:renderBrowser,settings:renderSettings,accounts:renderAccounts,network:renderNetwork,devices:renderDevices,services:renderServices,packages:renderPackages,security:renderSecurity,updates:renderUpdates,events:renderEvents,system:renderSystem})[w.id]?.(body)}
  function renderIfOpen(id){const w=windows.get(id);if(w)renderApp(w)}
  function explorerNavigate(path){if(roots[path])path=roots[path];path=path==='Inicio'||path==='Este equipo'?path:normalizePath(path);if(path!=='Inicio'&&path!=='Este equipo'&&!exists(path)){toast('La ubicación no existe','info');return}explorerPath=path;explorerSelected=null;explorerQuery='';renderIfOpen('explorer')}
  function fileIcon(p){const f=fs[p];return f?.kind==='folder'?'folder':f?.kind==='image'?'image':/\.(c|h|cpp|rs|py|asm|s)$/i.test(p)?'code':'file-text'}
  function fileSize(p){const f=fs[p];if(!f||f.kind==='folder')return '—';if(f.kind==='image')return '614 KB';return Math.max(1,Math.round(new Blob([f.content]).size/1024))+' KB'}
  function explorerOpen(path){path=normalizePath(path);const f=fs[path];if(!f)return;if(f.kind==='folder')explorerNavigate(path);else if(f.kind==='image')openApp('gallery');else openEditor(path)}
  function renderExplorer(body){const shortcuts=[['Inicio','home','Inicio'],['Escritorio','layout-grid',roots.Escritorio],['Documentos','folder',roots.Documentos],['Proyectos','code',roots.Proyectos],['Descargas','arrow-up',roots.Descargas],['Imágenes','image',roots.Imágenes],['Este equipo','hard-drive','Este equipo']];
    const nav=`<div class="explorer-sidebar"><div class="sidebar-heading">ACCESO RÁPIDO</div>${shortcuts.map(([name,ic,path])=>`<button class="sidebar-link ${explorerPath===path?'active':''}" data-nav="${esc(path)}">${ico(ic)} ${esc(name)}</button>`).join('')}<div class="sidebar-line"></div><div class="sidebar-heading">UNIDADES</div><button class="sidebar-link ${explorerPath==='C:\\'?'active':''}" data-nav="C:\\">${ico('hard-drive')} Disco local (C:)</button><button class="sidebar-link ${explorerPath==='D:\\'?'active':''}" data-nav="D:\\">${ico('hard-drive')} Datos (D:)</button><div class="sidebar-line"></div><div class="sidebar-heading">SISTEMA</div><button class="sidebar-link" data-launch="disks">${ico('activity')} Administración de discos</button></div>`;
    const top=`<div class="app-toolbar"><button class="tool-btn" data-explorer="up" title="Subir un nivel">${ico('arrow-up')}</button><button class="tool-btn" data-explorer="back" title="Inicio">${ico('arrow-left')}</button><button class="tool-btn" data-explorer="refresh" title="Actualizar">${ico('refresh')}</button><span class="location-field" title="${esc(explorerPath)}">${ico('hard-drive')} ${esc(explorerPath==='Inicio'?'Inicio':explorerPath)}</span><input class="input file-search" id="file-query" placeholder="Buscar aquí…" value="${esc(explorerQuery)}" aria-label="Buscar archivos"><span class="toolbar-divider"></span><button class="tool-btn" data-explorer="folder" title="Nueva carpeta">${ico('folder-plus')}</button><button class="tool-btn" data-explorer="file" title="Nuevo documento">${ico('file-plus')}</button><button class="tool-btn" data-explorer="rename" title="Renombrar" ${!explorerSelected?'disabled':''}>${ico('pencil')}</button><button class="tool-btn" data-explorer="copy" title="Copiar" ${!explorerSelected?'disabled':''}>${ico('copy')}</button><button class="tool-btn" data-explorer="paste" title="Pegar" ${!clipboardPath?'disabled':''}>${ico('save')}</button><button class="tool-btn" data-explorer="delete" title="Eliminar" ${!explorerSelected?'disabled':''}>${ico('trash')}</button></div>`;
    let inner='';if(explorerPath==='Inicio'){const recent=['C:\\Users\\Raul\\Documents\\Arquitectura.md','C:\\Users\\Raul\\Projects\\Lúmira\\README.md','C:\\Lúmira\\Resources\\Wallpapers\\Default.png'];inner=`<div class="file-header-row"><div><h2>Acceso rápido</h2><p>Ubicaciones frecuentes y documentos recientes.</p></div><span class="pill">ARCHIVOS SIMULADOS</span></div><div class="drive-grid">${[['Documentos',roots.Documentos,'folder'],['Proyectos',roots.Proyectos,'code'],['Este equipo','Este equipo','hard-drive'],['Imágenes',roots.Imágenes,'image']].map(([name,path,ic])=>`<button class="drive-card" data-nav="${esc(path)}"><span class="drive-card-top">${ico(ic)} ${name}</span><small>Abrir ubicación</small></button>`).join('')}</div><div class="file-header-row" style="padding-top:0"><h2 style="font-size:13px">Archivos recientes</h2></div>${recent.map(p=>`<button class="file-row" data-file="${esc(p)}"><span class="filename">${ico(fileIcon(p))}<span>${esc(basename(p))}</span></span><span>${fs[p]?.kind==='image'?'Imagen':'Documento'}</span><span>${fileSize(p)}</span><span>24/11/2026</span></button>`).join('')}`}
    else if(explorerPath==='Este equipo'){inner=`<div class="file-header-row"><div><h2>Este equipo</h2><p>Dispositivos y unidades disponibles.</p></div><span class="pill">2 VOLUMENES · DEMO</span></div><div class="drive-grid">${[['Disco local (C:)','C:\\',68,'476 GB','152 GB libres'],['Datos (D:)','D:\\',34,'1,81 TB','1,19 TB libres']].map(([name,p,v,cap,free])=>`<button class="drive-card" data-nav="${esc(p)}"><span class="drive-card-top">${ico('hard-drive')} ${name}</span><div class="meter"><span style="width:${v}%"></span></div><small>${free} de ${cap} · NTFS (simulado)</small></button>`).join('')}</div>`}
    else {const dirs=children(explorerPath).filter(p=>basename(p).toLowerCase().includes(explorerQuery.toLowerCase())).sort((a,b)=>{if(fs[a].kind==='folder'&&fs[b].kind!=='folder')return -1;if(fs[b].kind==='folder'&&fs[a].kind!=='folder')return 1;return explorerSort==='type'?fs[a].kind.localeCompare(fs[b].kind):basename(a).localeCompare(basename(b),'es')});inner=`<div class="files-heading"><span>Nombre</span><span>Tipo</span><span>Tamaño</span><span>Modificado</span></div><div class="files-list">${dirs.length?dirs.map(p=>`<button class="file-row ${explorerSelected===p?'selected':''}" data-file="${esc(p)}"><span class="filename">${ico(fileIcon(p))}<span>${esc(basename(p))}</span></span><span>${fs[p].kind==='folder'?'Carpeta':fs[p].kind==='image'?'Imagen':'Documento'}</span><span>${fileSize(p)}</span><span>${esc(fs[p].modified||'—')}</span></button>`).join(''):`<div class="empty-state">${ico('folder')}<strong>Esta carpeta está vacía</strong><p>Utiliza los botones de la barra para crear archivos o carpetas.</p></div>`}</div>`}
    body.innerHTML=`<div class="app-root">${top}<div class="explorer-grid">${nav}<div class="explorer-main">${inner}</div></div><div class="app-status"><span>${explorerPath==='Inicio'?'Acceso rápido':explorerPath==='Este equipo'?'2 unidades':children(explorerPath).length+' elementos'} · Almacenamiento virtual local</span><span>${explorerSelected?esc(basename(explorerSelected)):'Lúmira Files'}</span></div></div>`;
    body.querySelectorAll('[data-nav]').forEach(b=>b.onclick=()=>explorerNavigate(b.dataset.nav));
    body.querySelectorAll('[data-file]').forEach(b=>{b.onclick=()=>{explorerSelected=b.dataset.file;body.querySelectorAll('[data-file]').forEach(x=>x.classList.toggle('selected',x===b));body.querySelectorAll('[data-explorer=rename],[data-explorer=copy],[data-explorer=delete]').forEach(x=>x.disabled=false)};b.ondblclick=()=>explorerOpen(b.dataset.file)});
    const field=body.querySelector('#file-query');field.oninput=e=>{explorerQuery=e.target.value;const start=field.selectionStart;renderExplorer(body);const f=body.querySelector('#file-query');f.focus();f.setSelectionRange(start,start)};
    body.querySelectorAll('[data-explorer]').forEach(b=>b.onclick=()=>explorerAction(b.dataset.explorer));
  }
  function explorerAction(cmd){const path=explorerPath;if(cmd==='refresh'){renderIfOpen('explorer');return}if(cmd==='back'){explorerNavigate('Inicio');return}if(cmd==='up'){explorerNavigate(['Inicio','Este equipo'].includes(path)?'Este equipo':parent(path));return}if(['Inicio','Este equipo'].includes(path)){toast('Selecciona una carpeta para modificar archivos','info');return}
    if(cmd==='folder'||cmd==='file'){ask(cmd==='folder'?'Nueva carpeta':'Nuevo documento',`Ubicación: ${path}`,cmd==='folder'?'NuevaCarpeta':'NuevoDocumento.txt',name=>{if(!validName(name))return toast('Nombre no válido','info');if(addPath(join(path,name),cmd==='folder'?'folder':'text',cmd==='file'?'Nuevo documento de Lúmira.\n':''))toast('Elemento creado','check');else toast('El nombre ya existe','info');renderIfOpen('explorer')},'Crear');return}
    if(cmd==='copy'){if(explorerSelected){clipboardPath=explorerSelected;toast('Elemento copiado al portapapeles virtual','copy');renderIfOpen('explorer')}return}
    if(cmd==='paste'){if(!clipboardPath)return;const dest=join(path,basename(clipboardPath));if(movePath(clipboardPath,dest,true))toast('Elemento duplicado en la ubicación','copy');else toast('No se ha podido pegar: comprueba el nombre y la ruta','info');renderIfOpen('explorer');return}
    if(!explorerSelected){toast('Selecciona primero un elemento','info');return}
    if(cmd==='delete'){const chosen=explorerSelected;confirmModal('Eliminar elemento',`¿Eliminar ${basename(chosen)} y su contenido de la simulación?`,()=>{deletePath(chosen);explorerSelected=null;renderIfOpen('explorer');toast('Elemento eliminado','trash')});return}
    if(cmd==='rename'){const chosen=explorerSelected;ask('Cambiar nombre','El nuevo nombre debe ser único en esta carpeta.',basename(chosen),name=>{if(!validName(name))return toast('Nombre no válido','info');const target=join(parent(chosen),name);if(movePath(chosen,target)){explorerSelected=target;renderIfOpen('explorer');toast('Nombre actualizado','check')}else toast('No se ha podido renombrar','info')},'Renombrar')}
  }
  const validName=n=>!!n&&n.trim()===n&&!/[\\/:*?"<>|]/.test(n)&&n!=='.'&&n!=='..';
  function openEditor(path){if(!fs[path]||fs[path].kind!=='text')return;editorPath=path;editorDirty=false;openApp('editor');renderIfOpen('editor')}
  function saveEditor(){const w=windows.get('editor');if(!w)return;const t=w.el.querySelector('#editor-area');if(!t||!exists(editorPath))return;fs[editorPath].content=t.value;fs[editorPath].modified=new Date().toLocaleDateString('es-ES');saveFs();editorDirty=false;const b=w.el.querySelector('#editor-dirty');if(b)b.textContent='';toast('Documento guardado','save');renderIfOpen('explorer')}
  function renderEditor(body){const entry=fs[editorPath]||{content:''};body.innerHTML=`<div class="app-root editor-app"><div class="app-toolbar"><span class="editor-file">${esc(editorPath)}</span><span id="editor-dirty" class="editor-dirty">${editorDirty?'●':''}</span><span class="toolbar-fill"></span><button class="tool-btn" data-edit="open">${ico('folder')} Abrir</button><button class="tool-btn" data-edit="saveas">${ico('copy')} Guardar como</button><button class="tool-btn primary" data-edit="save">${ico('save')} Guardar</button></div><textarea spellcheck="false" id="editor-area" class="editor-text" aria-label="Contenido del documento"></textarea><div class="app-status"><span id="editor-status">UTF-8 · Texto sin formato</span><span id="editor-count">0 caracteres</span></div></div>`;const t=body.querySelector('#editor-area');t.value=entry.content||'';const counter=()=>body.querySelector('#editor-count').textContent=`${t.value.length} caracteres · ${t.value.split('\n').length} líneas`;counter();t.oninput=()=>{editorDirty=true;body.querySelector('#editor-dirty').textContent='●';counter()};t.onkeydown=e=>{if(e.ctrlKey&&e.key.toLowerCase()==='s'){e.preventDefault();saveEditor()}if(e.key==='Tab'){e.preventDefault();const start=t.selectionStart;t.setRangeText('    ',start,t.selectionEnd,'end')}};body.querySelectorAll('[data-edit]').forEach(b=>b.onclick=()=>{const c=b.dataset.edit;if(c==='save')saveEditor();if(c==='open'){openApp('explorer');explorerNavigate(parent(editorPath))}if(c==='saveas')ask('Guardar copia','El archivo se guardará junto al documento actual.',basename(editorPath).replace(/(\.[^.]+)$/,'-copia$1'),name=>{if(!validName(name))return toast('Nombre no válido','info');const p=join(parent(editorPath),name);if(addPath(p,'text',t.value)){editorPath=p;editorDirty=false;renderEditor(body);toast('Copia guardada','save')}else toast('Ya existe un archivo con ese nombre','info')},'Guardar')})}

  function appendTerminal(t,type='normal'){termLines.push({t:String(t),type});if(termLines.length>280)termLines=termLines.slice(-280);renderTerminalHistory()}
  function renderTerminalHistory(){const box=document.querySelector('.terminal-scroll');if(!box)return;box.innerHTML=termLines.map(x=>`<div class="terminal-line ${x.type}">${esc(x.t)}</div>`).join('');box.scrollTop=box.scrollHeight}
  function renderTerminal(body){body.innerHTML=`<div class="terminal-app"><div class="terminal-head">${ico('terminal')} PowerShell no se está ejecutando · comandos virtuales de Lúmira <span style="margin-left:auto">UTF-8</span></div><div class="terminal-scroll" aria-live="polite"></div><div class="terminal-inputline"><span id="prompt-path">${esc(terminalCwd)} &gt;</span><input id="term-input" spellcheck="false" autocomplete="off" aria-label="Comando de terminal"></div></div>`;renderTerminalHistory();const input=body.querySelector('#term-input');input.focus();input.onkeydown=e=>{if(e.key==='Enter'){const command=input.value.trim();appendTerminal(`${terminalCwd} > ${command}`);if(command){termHistory.push(command);termIndex=termHistory.length;runTerminal(command)}input.value='';body.querySelector('#prompt-path').textContent=terminalCwd+' >'}else if(e.key==='ArrowUp'||e.key==='ArrowDown'){e.preventDefault();termIndex=Math.max(0,Math.min(termHistory.length,termIndex+(e.key==='ArrowUp'?-1:1)));input.value=termHistory[termIndex]||''}else if(e.key==='l'&&e.ctrlKey){e.preventDefault();termLines=[];renderTerminalHistory()}}}
  function resolveTerm(path){if(!path||path==='.')return terminalCwd;if(path==='..')return parent(terminalCwd);if(/^[A-Za-z]:/.test(path))return normalizePath(path);return normalizePath(join(terminalCwd,path))}
  function runTerminal(raw){const words=raw.match(/(?:[^\s"]+|"[^"]*")+/g)?.map(x=>x.replace(/^"|"$/g,''))||[];const name=(words.shift()||'').toLowerCase(),arg=words.join(' '),r=resolveTerm(arg);switch(name){
    case 'help':appendTerminal('Comandos: help, dir, ls, cd, pwd, cat, type, mkdir, touch, rm, del, copy, mv, echo, clear, cls, date, whoami, ver, sysinfo, tasklist, disk, open, theme, tiling, workspace, users, services, packages, history');break;
    case 'pwd':appendTerminal(terminalCwd);break;
    case 'ls':case 'dir':{const p=arg?resolveTerm(arg):terminalCwd;if(!exists(p)||fs[p].kind!=='folder')appendTerminal('Error: directorio no encontrado','error');else{appendTerminal('Directorio: '+p,'dim');for(const x of children(p))appendTerminal(`${fs[x].kind==='folder'?'<DIR>':'     '}   ${basename(x)}`);if(!children(p).length)appendTerminal('(vacío)','dim')}break}
    case 'cd':if(!arg){appendTerminal(terminalCwd);break}if(exists(r)&&fs[r].kind==='folder')terminalCwd=r;else appendTerminal('Error: directorio no encontrado','error');break;
    case 'cat':case 'type':if(exists(r)&&fs[r].kind==='text')appendTerminal(fs[r].content);else appendTerminal('Error: archivo de texto no encontrado','error');break;
    case 'mkdir':if(!arg||!validName(basename(r))||!addPath(r,'folder'))appendTerminal('Error: no se pudo crear la carpeta','error');else appendTerminal('Carpeta creada','success');renderIfOpen('explorer');break;
    case 'touch':if(!arg||!validName(basename(r))||!addPath(r,'text',''))appendTerminal('Error: no se pudo crear el archivo','error');else appendTerminal('Archivo creado','success');renderIfOpen('explorer');break;
    case 'rm':case 'del':if(deletePath(r))appendTerminal('Eliminado','success');else appendTerminal('Error: no se pudo eliminar','error');renderIfOpen('explorer');break;
    case 'mv':case 'copy':{const p=words.map(resolveTerm);if(p.length<2||!movePath(p[0],p[1],name==='copy'))appendTerminal('Uso: '+name+' ORIGEN DESTINO','error');else appendTerminal(name==='copy'?'Copiado':'Movido','success');renderIfOpen('explorer');break}
    case 'echo':appendTerminal(arg);break;
    case 'clear':case 'cls':termLines=[];renderTerminalHistory();break;
    case 'date':appendTerminal(new Date().toLocaleString('es-ES'));break;
    case 'whoami':appendTerminal('LUMIRA\\'+activeUser().name+' (sesión simulada)');break;
    case 'ver':appendTerminal('Lúmira Shell 0.8 · maqueta web, no kernel real');break;
    case 'sysinfo':appendTerminal('Sistema: Lúmira Shell (interfaz conceptual)\nNúcleo: no implementado en esta maqueta\nRuntime: navegador web\nArchivos: virtuales / navegador\nObjetivo: kernel C23 + MASM, PE32+, NTFS');break;
    case 'users':appendTerminal(accounts.map(a=>`${a.name} (${a.role})${a.id===activeUserId?' *':''}`).join('\n'));break;
    case 'services':appendTerminal(services.map(s=>`${s.name.padEnd(23)} ${s.running?'RUNNING':'STOPPED'}`).join('\n'));break;
    case 'packages':appendTerminal(packages.filter(p=>p.installed).map(p=>p.name+'  '+p.version).join('\n'));break;
    case 'tasklist':appendTerminal([...windows.values()].map(w=>`${w.app.name.padEnd(18)} espacio=${w.space}`).join('\n')||'(sin ventanas)');break;
    case 'disk':appendTerminal('C: NTFS (demo) 476 GB · 152 GB libres\nD: NTFS (demo) 1,81 TB · 1,19 TB libres');break;
    case 'open':{const a=apps.find(x=>x.id===arg.toLowerCase()||x.name.toLowerCase()===arg.toLowerCase());if(a)openApp(a.id);else if(exists(r))explorerOpen(r);else appendTerminal('Uso: open explorer|editor|settings|performance|disks|gallery|browser','error');break}
    case 'theme':if(['dark','light'].includes(arg)){setPref('theme',arg);appendTerminal('Tema actualizado','success')}else appendTerminal('Uso: theme dark|light');break;
    case 'tiling':setPref('tiling',arg==='on'?true:arg==='off'?false:!prefs.tiling);appendTerminal('Modo '+(prefs.tiling?'mosaico':'flotante'));break;
    case 'workspace':if(['1','2','3'].includes(arg))switchWorkspace(Number(arg));else appendTerminal('Uso: workspace 1|2|3');break;
    case 'history':appendTerminal(termHistory.map((v,i)=>`${i+1} ${v}`).join('\n'));break;
    default:appendTerminal(`Comando desconocido: ${name}. Escribe help.`,'error')
  }}
  const settingTabs=[['appearance','image','Apariencia'],['desktop','layout-grid','Escritorio'],['display','hard-drive','Pantallas'],['access','shield','Accesibilidad'],['users','users','Cuentas'],['network','wifi','Redes'],['devices','cpu','Dispositivos'],['sound','volume','Sonido'],['power','sun','Energía'],['privacy','shield','Privacidad'],['applications','package','Aplicaciones'],['update','refresh','Actualizaciones'],['time','calendar','Idioma y hora'],['about','info','Sistema']];
  const settingCard=(title,body)=>`<section class="setting-card"><h3>${title}</h3>${body}</section>`;
  const settingToggle=(name,key,on,sub='')=>`<div class="setting-row"><div class="copy"><strong>${name}</strong>${sub?`<small>${sub}</small>`:''}</div><button class="switch ${on?'on':''}" data-toggle-pref="${key}" aria-label="${esc(name)}" aria-pressed="${on}"></button></div>`;
  function settingsMarkup(){const extra=extendedSettingsMarkup(settingsTab);if(extra!==null)return extra;if(settingsTab==='appearance')return `<div class="small-title">PERSONALIZACIÓN</div><h2>Apariencia</h2><p class="section-sub">Superficies opacas, tipografía clara y colores equilibrados con el fondo de escritorio.</p>${settingCard('Tema',`<div class="setting-row"><div class="copy"><strong>Esquema de color</strong><small>Aspecto de ventanas y controles.</small></div><select class="select" data-pref-select="theme"><option value="dark" ${prefs.theme==='dark'?'selected':''}>Oscuro</option><option value="light" ${prefs.theme==='light'?'selected':''}>Claro</option></select></div>`)}${settingCard('Acento',`<p>Color utilizado para selección, foco y controles activos.</p><div class="accent-options">${Object.entries(accents).map(([key,value])=>`<button class="accent-swatch ${prefs.accent===key?'active':''}" data-accent="${key}" style="--swatch:${value}" title="${key}" aria-label="Color ${key}"></button>`).join('')}</div>`)}${settingCard('Fondo de escritorio',`<div class="wallpaper-choices">${[['default','Original'],['twilight','Violeta'],['graphite','Grafito']].map(([id,title])=>`<button class="wallpaper-card ${prefs.wallpaper===id?'active':''}" data-wallpaper="${id}"><div class="wallpaper-thumb" style="background-image:${wallpapers[id].includes('gradient')?wallpapers[id]:`url('${wallpapers[id]}')`}"></div><span>${title}</span></button>`).join('')}</div><div class="setting-row"><div class="copy"><strong>Oscurecer fondo</strong><small>Opacidad independiente del tema.</small></div><input id="dim-range" type="range" min="0" max="55" value="${prefs.wallpaperDim}"><span class="pill">${prefs.wallpaperDim}%</span></div><button class="tool-btn" id="custom-wallpaper-btn">${ico('image')} Elegir imagen local</button><input type="file" id="wallpaper-file" accept="image/png,image/jpeg,image/webp" hidden>`)}<div class="settings-note">La imagen Original es tu <strong>assets/wallpapers/Default.png</strong>, incluida sin modificar.</div>`;
    if(settingsTab==='desktop')return `<div class="small-title">ENTORNO GRÁFICO</div><h2>Escritorio</h2><p class="section-sub">Personaliza el comportamiento del gestor de ventanas y la densidad de la interfaz.</p>${settingCard('Ventanas',settingToggle('Mosaico automático','tiling',prefs.tiling,'Distribuye las ventanas abiertas en el espacio actual.')+settingToggle('Mostrar iconos del escritorio','desktopIcons',prefs.desktopIcons,'Los accesos siguen disponibles desde Inicio.'))}${settingCard('Densidad',`<div class="setting-row"><div class="copy"><strong>Espaciado de controles</strong><small>Útil para pantallas de distintas resoluciones.</small></div><select class="select" data-pref-select="density"><option value="comfortable" ${prefs.density==='comfortable'?'selected':''}>Normal</option><option value="compact" ${prefs.density==='compact'?'selected':''}>Compacto</option></select></div>`)}${settingCard('Atajos',`<p>Ctrl + Espacio: Inicio · Ctrl + K: Comandos · Ctrl + Alt + T: Terminal · Ctrl + Alt + 1–3: Escritorios · Ctrl + Alt + F: Mosaico · Ctrl + Alt + Tab: Vista de tareas.</p>`)}<div class="settings-note">El gestor conserva los estados de los espacios mientras la página permanece abierta.</div>`;
    if(settingsTab==='display')return `<div class="small-title">PANTALLAS</div><h2>Visualización</h2><p class="section-sub">Parámetros conceptuales de la futura plataforma gráfica. No cambian las propiedades del monitor real.</p>${settingCard('Pantalla actual',`<div class="setting-row"><div class="copy"><strong>Área de visualización</strong><small>Resolución del navegador web.</small></div><span class="pill">${window.innerWidth} × ${window.innerHeight}</span></div><div class="setting-row"><div class="copy"><strong>Escalado independiente por monitor</strong><small>Renderizado a DPI nativos por pantalla.</small></div><span class="pill">OBJETIVO</span></div><div class="setting-row"><div class="copy"><strong>HDR / VRR</strong><small>Depende de los controladores gráficos del sistema futuro.</small></div><span class="pill">OBJETIVO</span></div>`)}<div class="settings-note">Esta maqueta puede adaptarse al tamaño de la ventana, pero no controla pantallas externas, HDR ni VRR.</div>`;
    if(settingsTab==='access')return `<div class="small-title">ACCESIBILIDAD</div><h2>Accesibilidad</h2><p class="section-sub">Preferencias para reducir distracciones y facilitar la navegación.</p>${settingCard('Movimiento',settingToggle('Reducir animaciones','reducedMotion',prefs.reducedMotion,'Desactiva animaciones de ventanas y paneles.'))}${settingCard('Navegación',`<p>Los controles son accesibles mediante Tab, Intro y barra espaciadora. Esc cierra paneles. El editor puede guardar con Ctrl + S.</p>`)}<div class="settings-note">Esta maqueta no sustituye una implementación nativa de lectores de pantalla ni la API de accesibilidad de Lúmira.</div>`;
    return `<div class="small-title">INFORMACIÓN DEL SISTEMA</div><h2>Acerca de Lúmira</h2><p class="section-sub">Concepto de escritorio, construido como referencia visual para un sistema operativo independiente.</p>${settingCard('Lúmira Shell',`<div class="setting-row"><div class="copy"><strong>Versión de la maqueta</strong><small>HTML, CSS y JavaScript sin dependencias de red.</small></div><span class="pill">0.8</span></div><div class="setting-row"><div class="copy"><strong>Kernel objetivo</strong><small>Híbrido · C23 + MASM · PE32+ · NTFS.</small></div><span class="pill">DISEÑO</span></div><div class="setting-row"><div class="copy"><strong>Almacenamiento de demostración</strong><small>Archivos y preferencias guardados en el navegador.</small></div><span class="pill">LOCAL</span></div>`)}${settingCard('Reiniciar maqueta',`<p>Elimina los archivos virtuales y ajustes guardados por este prototipo. No afecta a archivos reales.</p><button class="tool-btn" id="reset-demo">${ico('refresh')} Restaurar datos de demostración</button>`)}<div class="settings-note">La interfaz no controla hardware, no ejecuta aplicaciones reales y no incluye el kernel Lúmira.</div>`;
  }
  function renderSettings(body){body.innerHTML=`<div class="settings-layout"><nav class="settings-nav">${settingTabs.map(([id,ic,name])=>`<button data-settings-tab="${id}" class="${settingsTab===id?'active':''}">${ico(ic)} ${name}</button>`).join('')}</nav><div class="settings-page">${settingsMarkup()}</div></div>`;body.querySelectorAll('[data-settings-tab]').forEach(b=>b.onclick=()=>{settingsTab=b.dataset.settingsTab;renderSettings(body)});body.querySelectorAll('[data-pref-select]').forEach(s=>s.onchange=e=>setPref(s.dataset.prefSelect,e.target.value));body.querySelectorAll('[data-toggle-pref]').forEach(b=>b.onclick=()=>setPref(b.dataset.togglePref,!prefs[b.dataset.togglePref]));body.querySelectorAll('[data-accent]').forEach(b=>b.onclick=()=>setPref('accent',b.dataset.accent));body.querySelectorAll('[data-wallpaper]').forEach(b=>b.onclick=()=>{setPref('wallpaper',b.dataset.wallpaper);toast('Fondo actualizado','image')});const dim=body.querySelector('#dim-range');if(dim)dim.oninput=e=>{prefs.wallpaperDim=Number(e.target.value);persist('prefs',prefs);applyPrefs();dim.nextElementSibling.textContent=e.target.value+'%'};const upload=body.querySelector('#wallpaper-file');if(upload){body.querySelector('#custom-wallpaper-btn').onclick=()=>upload.click();upload.onchange=e=>{const f=e.target.files[0];if(!f)return;if(!/^image\/(png|jpeg|webp)$/.test(f.type)||f.size>12*1024*1024){toast('Utiliza PNG, JPEG o WebP de menos de 12 MB','info');return}if(customWallpaper)URL.revokeObjectURL(customWallpaper);customWallpaper=URL.createObjectURL(f);setPref('wallpaper','custom');toast('Fondo local aplicado durante esta sesión','image')}}wireExtendedSettings(body);const reset=body.querySelector('#reset-demo');if(reset)reset.onclick=()=>confirmModal('Restaurar datos', 'Se restaurarán los datos y preferencias de esta maqueta web. No se tocará el ordenador.',()=>{for(const k of ['fs','prefs','accounts','activeUserId','devices','services','packages','sysOptions','eventLogs','updateStatus']){localStorage.removeItem('lumira-v08-'+k);if(k==='fs'||k==='prefs')localStorage.removeItem('lumira-v07-'+k)}location.reload()})}
  const chartSamples=[[],[],[],[]];
  function chartSvg(idx){const data=chartSamples[idx];if(!data.length)return '';const points=data.map((v,i)=>`${(i/49*100).toFixed(2)},${(54-v*.5).toFixed(2)}`).join(' ');return `<svg class="metric-chart" viewBox="0 0 100 54" preserveAspectRatio="none" aria-hidden="true"><polyline points="${points}" fill="none" stroke="var(--accent)" stroke-width="1.2" vector-effect="non-scaling-stroke"/></svg>`}
  function updateSamples(){chartSamples.forEach((a,i)=>{const base=[22,39,12,29][i];const v=Math.max(2,Math.min(95,base+10*Math.sin(Date.now()/4700+i*2)+8*Math.cos(Date.now()/2400+i*1.8)+Math.random()*7));a.push(v);if(a.length>50)a.shift()})}for(let i=0;i<50;i++)updateSamples();
  function renderPerformance(body){const readings=[['CPU','cpu',chartSamples[0].at(-1).toFixed(0)+'%','Carga de demostración'],['Memoria','memory',(6+chartSamples[1].at(-1)/50).toFixed(1)+' GB','Ejemplo: 16 GB disponibles'],['Disco','hard-drive',chartSamples[2].at(-1).toFixed(0)+'%','E/S ilustrativa'],['GPU','gpu',chartSamples[3].at(-1).toFixed(0)+'%','No se consulta una GPU real']];body.innerHTML=`<div class="performance-page"><div class="app-page-head"><div><h2>Procesos y rendimiento</h2><p>Visualización ilustrativa, no mediciones del ordenador.</p></div><span class="pill">DATOS SIMULADOS</span></div><div class="metric-grid">${readings.map(([title,ic,value,sub],i)=>`<div class="metric-card"><div class="metric-head"><strong>${title}</strong>${ico(ic)}</div><div class="metric-value">${value}</div><div class="metric-sub">${sub}</div>${chartSvg(i)}</div>`).join('')}</div><div class="app-page-head" style="margin-top:24px;margin-bottom:7px"><div><h2 style="font-size:15px">Aplicaciones abiertas</h2><p>Solo procesos visuales de esta maqueta.</p></div></div><table class="process-table"><thead><tr><th>Aplicación</th><th>Estado</th><th>Espacio</th><th>Acción</th></tr></thead><tbody>${[...windows.values()].map(w=>`<tr><td>${ico(w.app.icon)} ${esc(w.app.name)}</td><td>${w.minimized?'Minimizada':'Activa'}</td><td>${w.space}</td><td>${w.id==='performance'?'—':`<button data-end-app="${w.id}">Cerrar</button>`}</td></tr>`).join('')}</tbody></table></div>`;body.querySelectorAll('[data-end-app]').forEach(b=>b.onclick=()=>{closeWindow(b.dataset.endApp);renderIfOpen('performance')})}
  function renderDisks(body){body.innerHTML=`<div class="disk-layout"><div class="app-page-head"><div><h2>Administración de discos</h2><p>Modelo de particiones y volúmenes de Lúmira.</p></div><span class="pill">DISCOS VIRTUALES</span></div>${[['Disco 0','476 GB · GPT','C: · NTFS','68%','324 GB usados','152 GB libres','C:\\'],['Disco 1','1,81 TB · GPT','D: · NTFS','34%','620 GB usados','1,19 TB libres','D:\\']].map(([name,cap,vol,used,a,b,p])=>`<div class="disk-item"><div class="disk-head">${ico('hard-drive')}<div><strong>${name} · ${cap}</strong><span>${vol} · Partición de ejemplo</span></div><button class="tool-btn" style="margin-left:auto" data-disk-open="${esc(p)}">${ico('folder')} Examinar</button></div><div class="disk-segment"><span style="width:${used}"></span></div><div class="disk-stats"><span>${a}</span><span>${b}</span></div></div>`).join('')}<div class="settings-note">No se muestran discos reales. Formatear y particionar dispositivos del ordenador no está disponible en esta maqueta.</div></div>`;body.querySelectorAll('[data-disk-open]').forEach(b=>b.onclick=()=>{openApp('explorer');explorerNavigate(b.dataset.diskOpen)})}
  function renderGallery(body){body.innerHTML=`<div class="gallery-layout"><div class="app-page-head"><div><h2>Recursos visuales</h2><p>Fondo predeterminado del sistema operativo.</p></div><span class="pill">IMAGEN ORIGINAL</span></div><div class="wallpaper-preview"></div><div class="gallery-row"><div><strong>Default.png</strong><div class="section-sub">2048 × 1152 · PNG · assets/wallpapers/Default.png</div></div><button class="tool-btn primary" id="set-original-bg">${ico('image')} Establecer como fondo</button></div><div class="setting-card"><h3>Paleta de Lúmira</h3><p>Colores de interfaz elegidos a partir de los azules y violetas de esta imagen.</p><div class="gallery-swatches"><span style="background:#404080" title="#404080"></span><span style="background:#576cce" title="#576CCE"></span><span style="background:#7298de" title="#7298DE"></span><span style="background:#9aa7fb" title="#9AA7FB"></span><span style="background:#232637" title="#232637"></span></div></div></div>`;body.querySelector('#set-original-bg').onclick=()=>{setPref('wallpaper','default');toast('Fondo original aplicado','image')}}
  const internalPages={
    'lumira://inicio':{title:'Centro de Lúmira',desc:'Páginas locales y documentación disponible en esta maqueta.',links:[['lumira://sistema','Arquitectura del sistema','Kernel, procesos, memoria y almacenamiento'],['lumira://diseño','Diseño del escritorio','Interfaz, ventanas y accesibilidad'],['lumira://atajos','Atajos de teclado','Navegación rápida y productividad']]},
    'lumira://sistema':{title:'Arquitectura del sistema',desc:'Lúmira está diseñado como un sistema operativo propio: kernel híbrido en C23 y MASM, ejecutables PE32+, NTFS nativo y compatibilidad Win32 progresiva. Esta maqueta representa su escritorio, no su implementación.'},
    'lumira://diseño':{title:'Diseño del escritorio',desc:'La interfaz utiliza superficies mates y opacas, una jerarquía tipográfica contenida, acentos azul-violeta y un gestor de ventanas flotante y en mosaico. El fondo original es parte de la identidad gráfica.'},
    'lumira://atajos':{title:'Atajos de teclado',desc:'Ctrl + Espacio: Inicio · Ctrl + K: paleta de comandos · Ctrl + Alt + T: Terminal · Ctrl + Alt + 1, 2 o 3: espacios · Ctrl + Alt + F: mosaico · Ctrl + Alt + Tab: vista de tareas · Ctrl + S: guardar editor.'}
  };
  function renderBrowser(body){const pg=internalPages[browserUrl]||internalPages['lumira://inicio'];body.innerHTML=`<div class="browser-layout"><div class="app-toolbar"><button class="tool-btn" id="browser-home" title="Inicio">${ico('folder')}</button><button class="tool-btn" id="browser-refresh" title="Recargar">${ico('refresh')}</button><span class="location-field">${ico('shield')} <input id="browser-url" style="flex:1;background:none;border:none;color:var(--text);outline:none;font:11px Consolas,monospace;min-width:0" value="${esc(browserUrl)}" aria-label="Dirección"></span><button class="tool-btn" id="browser-go">Ir</button></div><div class="browser-content"><article class="browser-internal"><span class="small-title">LÚMIRA / DOCUMENTACIÓN LOCAL</span><h2>${esc(pg.title)}</h2><p>${esc(pg.desc)}</p><div class="doc-list">${(pg.links||[]).map(([url,title,sub])=>`<button class="doc-link" data-browser-page="${url}">${ico('file-text')}<span><strong>${esc(title)}</strong><small>${esc(sub)}</small></span></button>`).join('')}</div></article></div><div class="app-status"><span>Centro de documentación offline</span><span>Sin motor web integrado</span></div></div>`;const navigate=u=>{if(internalPages[u]){browserUrl=u;renderBrowser(body)}else if(/^https?:\/\/[^\s]+$/.test(u)){confirmModal('Abrir sitio externo', 'La dirección se abrirá en una pestaña nueva de tu navegador real, no dentro de Lúmira.',()=>window.open(u,'_blank','noopener,noreferrer'))}else toast('Dirección no válida o no disponible','info')};body.querySelector('#browser-home').onclick=()=>navigate('lumira://inicio');body.querySelector('#browser-refresh').onclick=()=>renderBrowser(body);body.querySelector('#browser-go').onclick=()=>navigate(body.querySelector('#browser-url').value.trim());body.querySelector('#browser-url').onkeydown=e=>{if(e.key==='Enter')navigate(e.target.value.trim())};body.querySelectorAll('[data-browser-page]').forEach(b=>b.onclick=()=>navigate(b.dataset.browserPage))}
  function ask(title,message,initial,onConfirm,button='Aceptar',withInput=true){const modal=$('modal-root');modal.innerHTML=`<div class="modal-scrim"><div class="modal" role="dialog" aria-modal="true" aria-label="${esc(title)}"><h2>${esc(title)}</h2><p>${esc(message)}</p>${withInput?`<input id="modal-input" class="input" value="${esc(initial)}" aria-label="Introducir valor">`:''}<div class="modal-actions"><button class="tool-btn" id="modal-cancel">Cancelar</button><button class="tool-btn primary" id="modal-accept">${esc(button)}</button></div></div></div>`;const close=()=>modal.innerHTML='';modal.querySelector('#modal-cancel').onclick=close;modal.querySelector('.modal-scrim').onclick=e=>{if(e.target===modal.querySelector('.modal-scrim'))close()};modal.querySelector('#modal-accept').onclick=()=>{const value=withInput?modal.querySelector('#modal-input').value.trim():undefined;close();onConfirm(value)};const inp=modal.querySelector('#modal-input');if(inp){inp.focus();inp.select();inp.onkeydown=e=>{if(e.key==='Enter')modal.querySelector('#modal-accept').click();if(e.key==='Escape')close()}}}
  const confirmModal=(title,text,action)=>ask(title,text,'',action,'Confirmar',false);
  function lockScreen(){showLoginScreen(false)}
  // Delegated actions on stable shells and desktop shortcuts.
  document.addEventListener('click',e=>{const launch=e.target.closest('[data-launch]');if(launch)openApp(launch.dataset.launch)});
  document.querySelectorAll('[data-shortcut]').forEach(b=>{b.ondblclick=()=>{openApp(b.dataset.shortcut);if(b.dataset.target)explorerNavigate(b.dataset.target)};b.onclick=()=>{document.querySelectorAll('[data-shortcut]').forEach(x=>x.classList.remove('selected'));b.classList.add('selected')};b.onkeydown=e=>{if(e.key==='Enter'){b.ondblclick()}}});
  $('desktop').addEventListener('contextmenu',e=>{if(e.target.closest('.os-window,.desktop-file'))return;e.preventDefault();openPanel('context');const menu=$('context-menu');menu.style.left=Math.min(e.clientX,innerWidth-menu.offsetWidth-8)+'px';menu.style.top=Math.min(e.clientY,innerHeight-menu.offsetHeight-62)+'px'});
  document.querySelectorAll('[data-context]').forEach(b=>b.onclick=()=>{const action=b.dataset.context;closePanels();if(action==='folder'){openApp('explorer');explorerNavigate(roots.Escritorio);explorerAction('folder')}else if(action==='explorer')openApp('explorer');else if(action==='tiling')setPref('tiling',!prefs.tiling);else {openApp('settings');settingsTab='appearance';renderIfOpen('settings')}});
  document.addEventListener('keydown',e=>{if(e.key==='Escape'){closePanels();hideOverview();return}if(e.ctrlKey&&e.code==='Space'){e.preventDefault();openPanel('launcher');return}if(e.ctrlKey&&e.key.toLowerCase()==='k'){e.preventDefault();openPanel('command');return}if(e.ctrlKey&&e.altKey){if(e.key.toLowerCase()==='t'){e.preventDefault();openApp('terminal')}else if(e.key.toLowerCase()==='f'){e.preventDefault();setPref('tiling',!prefs.tiling)}else if(['1','2','3'].includes(e.key)){e.preventDefault();switchWorkspace(Number(e.key))}else if(e.key==='Tab'){e.preventDefault();overview?hideOverview():showOverview()}}});
  window.addEventListener('resize',()=>{windows.forEach(w=>{if(w.maximized)styleWindow(w);else{w.geom.x=Math.min(w.geom.x,Math.max(5,$('desktop').clientWidth-110));w.geom.y=Math.min(w.geom.y,Math.max(5,$('desktop').clientHeight-45));w.geom.w=Math.min(w.geom.w,$('desktop').clientWidth-10);w.geom.h=Math.min(w.geom.h,$('desktop').clientHeight-10);styleWindow(w)}});if(prefs.tiling)arrangeWindows()});
  setInterval(()=>{updateSamples();if(windows.has('performance')&&!windows.get('performance').minimized)renderIfOpen('performance')},2100);
  // Extended system reference: account/session model, simulated operating-system
  // services and administration surfaces. These never access host OS resources.
  const seededAccounts=[
    {id:'raul',name:'Raúl',role:'Administrador',initials:'R',accent:'#9aa7fb'},
    {id:'guest',name:'Invitado',role:'Usuario estándar',initials:'I',accent:'#83bafe'}
  ];
  let accounts=load('accounts',seededAccounts);
  let activeUserId=load('activeUserId','raul');
  const activeUser=()=>accounts.find(a=>a.id===activeUserId)||accounts[0];
  const deviceDefaults=[
    {id:'gpu',name:'NVIDIA GeForce',group:'Pantallas',detail:'Objetivo de controlador GPU de Lúmira',enabled:true},
    {id:'cpu',name:'Procesador x86-64',group:'Procesadores',detail:'Arquitectura de referencia',enabled:true},
    {id:'nvme',name:'Controlador NVMe',group:'Almacenamiento',detail:'Dispositivo de almacenamiento virtual',enabled:true},
    {id:'ethernet',name:'Controlador Ethernet',group:'Red',detail:'Interfaz de red de demostración',enabled:true},
    {id:'bluetooth',name:'Adaptador Bluetooth',group:'Bluetooth',detail:'Perfil HID conceptual',enabled:true},
    {id:'audio',name:'Dispositivo de audio',group:'Audio',detail:'Salida estéreo simulada',enabled:true},
    {id:'usb',name:'Controlador USB xHCI',group:'USB',detail:'Dispositivos de entrada',enabled:true}
  ];
  let devices=load('devices',deviceDefaults);
  let services=load('services',[
    {id:'session',name:'Gestor de sesiones',description:'Sesiones y perfiles',running:true,critical:true},
    {id:'object',name:'Administrador de objetos',description:'Handles y objetos del sistema',running:true,critical:true},
    {id:'pnp',name:'Plug and Play',description:'Descubrimiento de hardware',running:true,critical:true},
    {id:'net',name:'Conectividad de red',description:'Interfaces y perfiles de red',running:true},
    {id:'audio',name:'Audio de Lúmira',description:'Rutas de sonido',running:true},
    {id:'update',name:'Actualizaciones',description:'Comprobación y despliegue',running:true},
    {id:'index',name:'Indexación',description:'Búsqueda de archivos',running:false},
    {id:'remote',name:'Acceso remoto',description:'Sesiones remotas opcionales',running:false}
  ]);
  let packages=load('packages',[
    {id:'explorer',name:'Lúmira Explorer',category:'Sistema',version:'0.8',installed:true,protected:true},
    {id:'terminal',name:'Lúmira Terminal',category:'Desarrollo',version:'0.8',installed:true,protected:true},
    {id:'editor',name:'Editor de texto',category:'Productividad',version:'0.8',installed:true},
    {id:'browser',name:'Centro de documentación',category:'Internet',version:'0.8',installed:true},
    {id:'monitor',name:'Monitor de procesos',category:'Sistema',version:'0.8',installed:true,protected:true},
    {id:'calculator',name:'Calculadora',category:'Utilidades',version:'1.0',installed:false},
    {id:'archive',name:'Gestor de archivos comprimidos',category:'Utilidades',version:'1.0',installed:false},
    {id:'ssh',name:'Herramientas SSH',category:'Redes',version:'1.0',installed:false},
    {id:'devtools',name:'Herramientas de desarrollo',category:'Desarrollo',version:'1.0',installed:false}
  ]);
  const optionDefaults={
    wifi:true,ethernet:true,bluetooth:true,firewall:true,smartScreen:true,telemetry:false,
    camera:false,microphone:true,location:false,volume:65,mute:false,output:'Altavoces',
    power:'Equilibrado',sleep:'Nunca',dns:'Automático (DHCP)',
    updatesAuto:true,nightLight:false,language:'Español (España)',timezone:'Europe/Madrid',
    scale:'125%',refresh:'160 Hz',notifications:true,screenLock:'Manual'
  };
  let sysOptions={...optionDefaults,...load('sysOptions',{})};
  let eventLogs=load('eventLogs',[
    {time:'09:18:12',level:'Información',source:'Shell',message:'Escritorio de demostración inicializado.'},
    {time:'09:18:14',level:'Información',source:'Session Manager',message:'Perfil local cargado.'},
    {time:'09:18:17',level:'Información',source:'PnP',message:'Dispositivos virtuales enumerados.'},
    {time:'09:18:20',level:'Advertencia',source:'GPU',message:'Aceleración nativa no disponible en esta maqueta web.'},
    {time:'09:18:21',level:'Información',source:'Storage',message:'Volúmenes NTFS de demostración preparados.'}
  ]);
  let updateStatus=load('updateStatus',{checked:false,installed:false,history:[]});
  const persistModel=(key,value)=>persist(key,value);
  function logEvent(level,source,message){
    eventLogs.unshift({time:new Date().toLocaleTimeString('es-ES'),level,source,message});
    eventLogs=eventLogs.slice(0,120);persistModel('eventLogs',eventLogs);
    if(windows.has('events'))renderIfOpen('events');
  }
  function setSysOption(key,value){
    sysOptions[key]=value;persistModel('sysOptions',sysOptions);
    document.querySelectorAll(`[data-control="${key}"]`).forEach(b=>b.classList.toggle('on',!!value));
    logEvent('Información','Configuración',`${key}: ${String(value)}`);
    if(windows.has('settings'))renderIfOpen('settings');
    if(windows.has('network'))renderIfOpen('network');
    if(windows.has('security'))renderIfOpen('security');
    toast('Preferencia de demostración actualizada','check');
  }
  const panelHead=(eyebrow,title,description)=>`<div class="app-page-head"><div><span class="small-title">${esc(eyebrow)}</span><h2>${esc(title)}</h2><p>${esc(description)}</p></div><span class="pill">SIMULACIÓN</span></div>`;
  const demoNotice=(text='Los datos y controles de esta pantalla son simulados: no modifican el hardware, las cuentas ni la seguridad de Windows.')=>`<div class="settings-note">${esc(text)}</div>`;
  const pill=(str,cls='')=>`<span class="status-pill ${cls}">${esc(str)}</span>`;
  const actionButton=(label,action,iconName='check',primary=false)=>`<button class="tool-btn ${primary?'primary':''}" data-ext-action="${action}">${ico(iconName)} ${esc(label)}</button>`;
  function refreshUserButton(){
    const user=activeUser();if(!user)return;
    $('user-button').textContent=user.initials||user.name[0].toUpperCase();
    $('user-button').title=`${user.name} · ${user.role} · Abrir opciones de sesión`;
    $('launcher-lock').innerHTML=`${ico('lock')} Bloquear sesión`;
  }
  function ensureHome(user){
    const root='C:\\Users\\'+(user.id==='raul'?'Raul':user.id);
    const dirs=[root,root+'\\Desktop',root+'\\Documents',root+'\\Downloads',root+'\\Pictures',root+'\\Projects'];
    for(const p of dirs)if(!fs[p])fs[p]={kind:'folder',content:'',modified:new Date().toLocaleDateString('es-ES')};
    const notes=root+'\\Documents\\Bienvenido.txt';
    if(!fs[notes])fs[notes]={kind:'text',content:`Perfil ${user.name}. Esta sesión es una maqueta local.\\n`,modified:new Date().toLocaleDateString('es-ES')};
    saveFs();
  }
  function configureUserPaths(){
    const home=activeUserId==='raul'?'Raul':activeUser().id;
    const base='C:\\Users\\'+home;
    roots.Documentos=base+'\\Documents';roots.Proyectos=base+'\\Projects';roots.Descargas=base+'\\Downloads';
    roots.Imágenes=base+'\\Pictures';roots.Escritorio=base+'\\Desktop';
    document.querySelectorAll('[data-shortcut="explorer"][data-target]').forEach(b=>{
      if(b.textContent.includes('Documentos'))b.dataset.target=roots.Documentos;
      if(b.textContent.includes('Proyectos'))b.dataset.target=roots.Proyectos;
    });
    terminalCwd=roots.Proyectos;explorerPath='Inicio';editorPath=roots.Documentos+'\\Bienvenido.txt';
    if(!fs[editorPath])fs[editorPath]={kind:'text',content:`Sesión de ${activeUser().name}.`,modified:new Date().toLocaleDateString('es-ES')};
    saveFs();
  }
  function switchUser(id){
    const next=accounts.find(a=>a.id===id);if(!next)return;
    for(const w of windows.values())w.el.remove();
    windows.clear();focused=null;workspace=1;closePanels();hideOverview();
    activeUserId=id;persistModel('activeUserId',id);
    ensureHome(next);configureUserPaths();refreshUserButton();refreshTaskbar();
    document.querySelectorAll('[data-space]').forEach(b=>b.classList.toggle('active',b.dataset.space==='1'));
    $('modal-root').innerHTML='';
    logEvent('Información','Sesión',`Inicio de sesión simulado: ${next.name}`);
    notify('Sesión activa',`Perfil de demostración: ${next.name}`);
  }
  function showLoginScreen(signedOut=false){
    closePanels();hideOverview();
    const root=$('modal-root'),date=new Date();
    root.innerHTML=`<div class="session-screen" role="dialog" aria-modal="true" aria-label="Pantalla de acceso a Lúmira">
      <div class="session-wallpaper"></div><div class="session-center">
      <img class="session-logo" src="assets/lumira.svg" alt=""><div class="session-clock">${date.toLocaleTimeString('es-ES',{hour:'2-digit',minute:'2-digit'})}</div>
      <div class="session-date">${date.toLocaleDateString('es-ES',{weekday:'long',day:'numeric',month:'long'})}</div>
      <div class="session-heading">${signedOut?'Selecciona una cuenta':'Sesión bloqueada'}</div>
      <div class="session-accounts">${accounts.map(a=>`<button class="session-account ${a.id===activeUserId?'selected':''}" data-login="${esc(a.id)}"><span class="account-avatar">${esc(a.initials)}</span><span><strong>${esc(a.name)}</strong><small>${esc(a.role)}</small></span>${ico('chevron-right')}</button>`).join('')}</div>
      <p class="session-disclaimer">Demostración de interfaz: sin contraseñas ni autenticación real.</p>
      </div><div class="session-footer">LÚMIRA SHELL 0.8 · PROTOTIPO INTERACTIVO</div></div>`;
    root.querySelectorAll('[data-login]').forEach(b=>b.onclick=()=>switchUser(b.dataset.login));
  }
  function showSessionMenu(){
    closePanels();
    const root=$('modal-root'),a=activeUser();
    root.innerHTML=`<div class="modal-scrim"><div class="modal account-dialog" role="dialog" aria-modal="true" aria-label="Sesión">
      <div class="account-identity"><span class="account-avatar large">${esc(a.initials)}</span><div><h2>${esc(a.name)}</h2><p>${esc(a.role)} · Lúmira local (simulado)</p></div></div>
      <div class="session-actions">
        <button data-session-action="manage">${ico('users')} Gestionar cuentas</button>
        <button data-session-action="lock">${ico('lock')} Bloquear</button>
        <button data-session-action="switch">${ico('users')} Cambiar usuario</button>
        <button data-session-action="out">${ico('logout')} Cerrar sesión</button>
      </div><div class="modal-actions"><button class="tool-btn" id="session-cancel">Cerrar</button></div></div></div>`;
    root.querySelector('#session-cancel').onclick=()=>root.innerHTML='';
    root.querySelector('.modal-scrim').onclick=e=>{if(e.target===root.querySelector('.modal-scrim'))root.innerHTML=''};
    root.querySelectorAll('[data-session-action]').forEach(b=>b.onclick=()=>{
      const op=b.dataset.sessionAction;root.innerHTML='';
      if(op==='manage')openApp('accounts');
      else showLoginScreen(op==='out'||op==='switch');
    });
  }
  function renderAccounts(body){
    const user=activeUser();
    body.innerHTML=`<div class="ext-page">${panelHead('IDENTIDAD Y SESIONES','Usuarios y cuentas','Perfiles locales, roles y control de sesiones de Lúmira.')}
      <div class="ext-summary"><div><small>SESIÓN ACTIVA</small><strong>${esc(user.name)}</strong><span>${esc(user.role)}</span></div><div><small>CUENTAS LOCALES</small><strong>${accounts.length}</strong><span>Perfiles de demostración</span></div><div><small>AUTENTICACIÓN</small><strong>Conceptual</strong><span>Sin credenciales reales</span></div></div>
      <div class="ext-section-title"><h3>Cuentas de usuario</h3>${user.role==='Administrador'?actionButton('Crear cuenta','add-user','users',true):pill('Gestión restringida')}</div>
      <div class="ext-list">${accounts.map(a=>`<div class="ext-item"><span class="account-avatar">${esc(a.initials)}</span><div class="ext-item-copy"><strong>${esc(a.name)} ${a.id===activeUserId?pill('ACTIVA','good'):''}</strong><small>${esc(a.role)} · C:\\Users\\${esc(a.id==='raul'?'Raul':a.id)}</small></div><div class="ext-actions">${a.id!==activeUserId?`<button class="tool-btn" data-switch-to="${esc(a.id)}">Cambiar</button>`:''}${a.id!==activeUserId&&user.role==='Administrador'?`<button class="tool-btn" data-role-account="${esc(a.id)}">Cambiar rol</button><button class="tool-btn" data-remove-account="${esc(a.id)}">Eliminar</button>`:''}</div></div>`).join('')}</div>
      <div class="ext-section-title"><h3>Modelo de seguridad previsto</h3></div>
      <div class="ext-cards two"><div class="ext-card"><strong>SID y tokens</strong><p>Identidad independiente del nombre visible, privilegios por proceso y sesiones aisladas.</p></div><div class="ext-card"><strong>ACL y herencia</strong><p>DACL, propietarios y auditoría en objetos y archivos NTFS del sistema definitivo.</p></div></div>
      ${demoNotice('La creación y el cambio de cuentas solo modifican el prototipo. No se almacenan contraseñas ni se aplica una ACL real.')}</div>`;
    const addUser=body.querySelector('[data-ext-action="add-user"]');if(addUser)addUser.onclick=()=>ask('Crear cuenta de demostración','Nombre visible de la nueva cuenta.', '',name=>{
      if(!name||name.length>24||/[<>\\/]/.test(name)){toast('Nombre de cuenta no válido','info');return}
      const id='u'+Date.now().toString(36).slice(-7);
      accounts.push({id,name,role:'Usuario estándar',initials:name.trim()[0].toUpperCase(),accent:'#83bafe'});
      persistModel('accounts',accounts);ensureHome(accounts.at(-1));logEvent('Información','Usuarios',`Cuenta de demostración creada: ${name}`);renderAccounts(body);
    },'Crear');
    body.querySelectorAll('[data-switch-to]').forEach(b=>b.onclick=()=>showLoginScreen(true));
    body.querySelectorAll('[data-role-account]').forEach(b=>b.onclick=()=>{
      if(activeUser().role!=='Administrador')return;
      const other=accounts.find(x=>x.id===b.dataset.roleAccount);if(!other)return;
      other.role=other.role==='Administrador'?'Usuario estándar':'Administrador';
      persistModel('accounts',accounts);logEvent('Advertencia','Usuarios',`Rol modificado: ${other.name} → ${other.role}`);renderAccounts(body);
    });
    body.querySelectorAll('[data-remove-account]').forEach(b=>b.onclick=()=>{
      if(activeUser().role!=='Administrador')return;

      const id=b.dataset.removeAccount,a=accounts.find(x=>x.id===id);
      confirmModal('Eliminar cuenta',`¿Eliminar el perfil de demostración ${a?.name||id}? Se conservarán los archivos virtuales del perfil.`,()=>{
        accounts=accounts.filter(x=>x.id!==id);persistModel('accounts',accounts);logEvent('Advertencia','Usuarios',`Cuenta eliminada: ${a?.name||id}`);renderAccounts(body);
      });
    });
  }
  function renderNetwork(body){
    const connected=sysOptions.ethernet&&services.find(x=>x.id==='net')?.running;
    body.innerHTML=`<div class="ext-page">${panelHead('CONECTIVIDAD','Centro de redes','Estado de adaptadores, perfiles y protocolos configurables.')}
      <div class="ext-summary"><div><small>ESTADO PRINCIPAL</small><strong>${connected?'Conectado':'Sin enlace'}</strong><span>Ethernet · demostración</span></div><div><small>IPv4</small><strong>192.168.1.42</strong><span>Dirección ficticia</span></div><div><small>DNS</small><strong>${esc(sysOptions.dns)}</strong><span>Preferencia del prototipo</span></div></div>
      <h3 class="ext-heading">Adaptadores</h3>
      ${[['ethernet','Ethernet','Conexión por cable','wifi'],['wifi','Wi-Fi','Red inalámbrica · LúmiraLab','wifi'],['bluetooth','Bluetooth','Dispositivos cercanos','bluetooth']].map(([key,name,desc,ic])=>`<div class="ext-item">${ico(ic)}<div class="ext-item-copy"><strong>${name}</strong><small>${desc}</small></div><button class="switch ${sysOptions[key]?'on':''}" data-option-toggle="${key}" aria-label="Alternar ${name}" aria-pressed="${sysOptions[key]}"></button></div>`).join('')}
      <div class="ext-section-title"><h3>Diagnóstico</h3>${actionButton('Probar conexión','test-network','activity')}</div>
      <div class="ext-cards two"><div class="ext-card"><strong>Configuración de IP</strong><p>DHCPv4 · IPv6 SLAAC · gateway 192.168.1.1 (datos ficticios).</p></div><div class="ext-card"><strong>DNS</strong><p>Resolver con caché, DNS-over-TLS y DNS-over-HTTPS como objetivos de Lúmira.</p></div></div>
      ${demoNotice('Los interruptores de red cambian estados simulados. No conectan o desconectan realmente Wi-Fi, Bluetooth ni Ethernet.')}</div>`;
    body.querySelectorAll('[data-option-toggle]').forEach(b=>b.onclick=()=>setSysOption(b.dataset.optionToggle,!sysOptions[b.dataset.optionToggle]));
    body.querySelector('[data-ext-action="test-network"]').onclick=()=>{
      const ok=sysOptions.ethernet||sysOptions.wifi;
      logEvent(ok?'Información':'Advertencia','Red',ok?'Diagnóstico simulado completado':'No hay adaptadores activos');
      notify(ok?'Conectividad virtual correcta':'Sin conexión virtual',ok?'Comprobación ilustrativa: no se ha enviado tráfico real.':'Activa una interfaz en la maqueta.');
    };
  }
  function renderDevices(body){
    body.innerHTML=`<div class="ext-page">${panelHead('HARDWARE','Administrador de dispositivos','Enumeración, categorías y estados de controladores de ejemplo.')}
    <div class="ext-summary"><div><small>DISPOSITIVOS</small><strong>${devices.length}</strong><span>Enumerados en la maqueta</span></div><div><small>ACTIVOS</small><strong>${devices.filter(d=>d.enabled).length}</strong><span>Estados simulados</span></div><div><small>PLATAFORMA</small><strong>x86-64</strong><span>Objetivo inicial</span></div></div>
    ${[...new Set(devices.map(d=>d.group))].map(g=>`<div class="ext-section-title"><h3>${esc(g)}</h3></div>${devices.filter(d=>d.group===g).map(d=>`<div class="ext-item">${ico(d.id==='gpu'?'gpu':d.id==='ethernet'?'wifi':d.id==='nvme'?'hard-drive':d.id==='audio'?'volume':'cpu')}<div class="ext-item-copy"><strong>${esc(d.name)}</strong><small>${esc(d.detail)}</small></div>${pill(d.enabled?'Activo':'Deshabilitado',d.enabled?'good':'')}<button class="tool-btn" data-device-toggle="${d.id}">${d.enabled?'Deshabilitar':'Habilitar'}</button></div>`).join('')}`).join('')}
    ${demoNotice('El listado no representa el hardware de tu ordenador. Deshabilitar un dispositivo solo modifica este escenario de pruebas.')}</div>`;
    body.querySelectorAll('[data-device-toggle]').forEach(b=>b.onclick=()=>{
      const d=devices.find(x=>x.id===b.dataset.deviceToggle);if(!d)return;d.enabled=!d.enabled;
      persistModel('devices',devices);logEvent('Advertencia','Dispositivos',`${d.name}: ${d.enabled?'habilitado':'deshabilitado'} (simulación)`);renderDevices(body);
    });
  }
  function renderServices(body){
    body.innerHTML=`<div class="ext-page">${panelHead('SERVICIOS','Gestor de servicios','Dependencias, inicio, detención y supervisión de procesos de fondo.')}
    <div class="ext-summary"><div><small>SERVICIOS</small><strong>${services.length}</strong><span>Definidos</span></div><div><small>EJECUTÁNDOSE</small><strong>${services.filter(s=>s.running).length}</strong><span>Estados locales</span></div><div><small>PROTEGIDOS</small><strong>${services.filter(s=>s.critical).length}</strong><span>No se pueden detener</span></div></div>
    <table class="ext-table"><thead><tr><th>Servicio</th><th>Descripción</th><th>Estado</th><th>Acción</th></tr></thead><tbody>${services.map(s=>`<tr><td><strong>${esc(s.name)}</strong></td><td>${esc(s.description)}</td><td>${pill(s.running?'En ejecución':'Detenido',s.running?'good':'')}</td><td>${s.critical?pill('Protegido'):`<button class="tool-btn" data-service-toggle="${s.id}">${s.running?'Detener':'Iniciar'}</button>`}</td></tr>`).join('')}</tbody></table>
    ${demoNotice('Los servicios son estados de demostración; no se manipulan procesos del host ni componentes reales de Lúmira.')}</div>`;
    body.querySelectorAll('[data-service-toggle]').forEach(b=>b.onclick=()=>{
      const s=services.find(x=>x.id===b.dataset.serviceToggle);if(!s||s.critical)return;
      s.running=!s.running;persistModel('services',services);
      logEvent('Información','Servicios',`${s.name}: ${s.running?'iniciado':'detenido'}`);
      renderServices(body);if(windows.has('network'))renderIfOpen('network');
    });
  }
  function renderPackages(body){
    body.innerHTML=`<div class="ext-page">${panelHead('SOFTWARE','Aplicaciones y paquetes','Catálogo de ejemplo del futuro gestor Lúmira Package Manager.')}
      <div class="ext-summary"><div><small>INSTALADOS</small><strong>${packages.filter(p=>p.installed).length}</strong><span>Paquetes de demostración</span></div><div><small>DISPONIBLES</small><strong>${packages.length}</strong><span>En catálogo</span></div><div><small>GESTOR</small><strong>LPM</strong><span>Diseño conceptual</span></div></div>
      <h3 class="ext-heading">Catálogo local</h3><div class="ext-list">${packages.map(p=>`<div class="ext-item">${ico('package')}<div class="ext-item-copy"><strong>${esc(p.name)}</strong><small>${esc(p.category)} · Versión ${esc(p.version)}</small></div>${pill(p.installed?'Instalado':'Disponible',p.installed?'good':'')}${p.protected?pill('Sistema'):`<button class="tool-btn" data-package-toggle="${p.id}">${p.installed?'Desinstalar':'Instalar'}</button>`}</div>`).join('')}</div>
      ${demoNotice('Las instalaciones solo cambian las entradas de este catálogo. No se descargan ejecutables ni se modifica tu sistema.')}</div>`;
    body.querySelectorAll('[data-package-toggle]').forEach(b=>b.onclick=()=>{
      const p=packages.find(x=>x.id===b.dataset.packageToggle);if(!p||p.protected)return;
      p.installed=!p.installed;persistModel('packages',packages);
      logEvent('Información','LPM',`${p.name}: ${p.installed?'instalado':'desinstalado'} (simulación)`);renderPackages(body);
    });
  }
  function renderSecurity(body){
    body.innerHTML=`<div class="ext-page">${panelHead('PROTECCIÓN','Seguridad de Lúmira','Controles de acceso, firewall, auditoría y permisos de aplicaciones.')}
      <div class="ext-summary"><div><small>FIREWALL</small><strong>${sysOptions.firewall?'Activado':'Desactivado'}</strong><span>Estado simulado</span></div><div><small>SESIÓN</small><strong>${esc(activeUser().role)}</strong><span>${esc(activeUser().name)}</span></div><div><small>AUDITORÍA</small><strong>${eventLogs.length} eventos</strong><span>Registro del prototipo</span></div></div>
      <h3 class="ext-heading">Protección del sistema</h3>
      ${[['firewall','Firewall de conexiones','Filtrado stateful y reglas por aplicación.'],['smartScreen','Verificación de aplicaciones','Política futura de firmas e integridad.'],['telemetry','Diagnósticos opcionales','Informes locales para depuración.']].map(([key,label,desc])=>`<div class="ext-item">${ico('shield')}<div class="ext-item-copy"><strong>${label}</strong><small>${desc}</small></div><button class="switch ${sysOptions[key]?'on':''}" data-option-toggle="${key}" aria-pressed="${sysOptions[key]}"></button></div>`).join('')}
      <div class="ext-section-title"><h3>Permisos de aplicaciones</h3></div>
      ${[['camera','Cámara'],['microphone','Micrófono'],['location','Ubicación']].map(([key,label])=>`<div class="ext-item">${ico('key')}<div class="ext-item-copy"><strong>${label}</strong><small>Acceso de aplicaciones sujeto a consentimiento.</small></div><button class="switch ${sysOptions[key]?'on':''}" data-option-toggle="${key}" aria-pressed="${sysOptions[key]}"></button></div>`).join('')}
      <div class="ext-section-title"><h3>Auditoría</h3>${actionButton('Abrir eventos','open-events','file-text')}</div>
      ${demoNotice('El firewall, los permisos, los tokens y la protección son controles visuales, no mecanismos de seguridad efectivos.')}</div>`;
    body.querySelectorAll('[data-option-toggle]').forEach(b=>b.onclick=()=>setSysOption(b.dataset.optionToggle,!sysOptions[b.dataset.optionToggle]));
    body.querySelector('[data-ext-action="open-events"]').onclick=()=>openApp('events');
  }
  function renderUpdates(body){
    body.innerHTML=`<div class="ext-page">${panelHead('MANTENIMIENTO','Actualizaciones y recuperación','Estado de canal, revisión de versiones y estrategia de recuperación.')}
      <div class="ext-summary"><div><small>CANAL</small><strong>Desarrollo</strong><span>Compilaciones locales</span></div><div><small>VERSIÓN</small><strong>0.8</strong><span>Maqueta Shell</span></div><div><small>ESTADO</small><strong>${updateStatus.installed?'Al día':updateStatus.checked?'Revisión disponible':'Sin comprobar'}</strong><span>Datos simulados</span></div></div>
      <div class="ext-section-title"><h3>Actualización del sistema</h3>${actionButton('Buscar actualizaciones','check-update','refresh',true)}</div>
      <div class="ext-card"><strong>${updateStatus.checked?(updateStatus.installed?'Paquetes de prueba aplicados':'Vista previa de actualización 0.8.1'):'Comprobación pendiente'}</strong><p>${updateStatus.checked?'Simulación de actualización transaccional y reversión; no descarga ni modifica archivos.':'Pulsa Buscar actualizaciones para iniciar una comprobación local simulada.'}</p>${updateStatus.checked&&!updateStatus.installed?actionButton('Aplicar actualización de ejemplo','apply-update','check'):''}</div>
      <div class="ext-section-title"><h3>Historial</h3></div><div class="ext-list">${updateStatus.history.length?updateStatus.history.map(s=>`<div class="ext-item">${ico('check')}<div class="ext-item-copy"><strong>${esc(s)}</strong><small>Actualización ilustrativa completada</small></div>${pill('Completada','good')}</div>`).join(''):'<div class="ext-empty">No hay actualizaciones de demostración aplicadas.</div>'}</div>
      <div class="ext-section-title"><h3>Recuperación</h3></div><div class="ext-card"><strong>Imagen del sistema y rollback</strong><p>Objetivos: partición de recuperación, firmas, snapshots e instalación transaccional.</p></div>
      ${demoNotice('Esta pantalla representa un flujo de diseño. No instala software, no busca actualizaciones reales ni altera Windows.')}</div>`;
    body.querySelector('[data-ext-action="check-update"]').onclick=()=>{updateStatus.checked=true;persistModel('updateStatus',updateStatus);logEvent('Información','Actualizaciones','Comprobación simulada finalizada');renderUpdates(body)};
    const apply=body.querySelector('[data-ext-action="apply-update"]');if(apply)apply.onclick=()=>{
      updateStatus.installed=true;updateStatus.history.unshift(`Lúmira Shell 0.8.1 · ${new Date().toLocaleDateString('es-ES')}`);
      persistModel('updateStatus',updateStatus);logEvent('Información','Actualizaciones','Paquete simulado aplicado');renderUpdates(body);
    };
  }
  let eventFilter='Todos';
  function renderEvents(body){
    const list=eventFilter==='Todos'?eventLogs:eventLogs.filter(e=>e.level===eventFilter);
    body.innerHTML=`<div class="ext-page">${panelHead('DIAGNÓSTICO','Visor de eventos','Registro de acciones de la maqueta, exportable como datos JSON.')}
      <div class="ext-section-title"><h3>${list.length} eventos</h3><div class="ext-actions"><select class="select" id="event-filter">${['Todos','Información','Advertencia','Error'].map(l=>`<option ${eventFilter===l?'selected':''}>${l}</option>`).join('')}</select>${actionButton('Exportar JSON','export-events','save')}${actionButton('Limpiar','clear-events','trash')}</div></div>
      <table class="ext-table event-table"><thead><tr><th>Hora</th><th>Nivel</th><th>Origen</th><th>Descripción</th></tr></thead><tbody>${list.map(e=>`<tr><td>${esc(e.time)}</td><td>${pill(e.level,e.level==='Información'?'good':e.level==='Error'?'bad':'warn')}</td><td>${esc(e.source)}</td><td>${esc(e.message)}</td></tr>`).join('')||'<tr><td colspan="4">No hay eventos para este filtro.</td></tr>'}</tbody></table>
      ${demoNotice('Se registran operaciones de esta página, no sucesos reales del kernel de Lúmira ni del sistema anfitrión.')}</div>`;
    body.querySelector('#event-filter').onchange=e=>{eventFilter=e.target.value;renderEvents(body)};
    body.querySelector('[data-ext-action="clear-events"]').onclick=()=>confirmModal('Borrar eventos','Se vaciará el historial local de la maqueta.',()=>{eventLogs=[];persistModel('eventLogs',eventLogs);renderEvents(body)});
    body.querySelector('[data-ext-action="export-events"]').onclick=()=>{
      const blob=new Blob([JSON.stringify(eventLogs,null,2)],{type:'application/json'}),url=URL.createObjectURL(blob);
      const a=document.createElement('a');a.href=url;a.download='lumira-events-demo.json';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
      toast('Archivo JSON preparado','save');
    };
  }
  function renderSystem(body){
    body.innerHTML=`<div class="ext-page">${panelHead('ARQUITECTURA','Información del sistema','Vista estructurada de la plataforma que estamos diseñando.')}
      <div class="system-hero"><img src="assets/lumira.svg" alt=""><div><strong>Lúmira</strong><span>Shell Reference 0.8 · Interfaz web offline</span></div>${pill('DISEÑO DE REFERENCIA')}</div>
      <div class="ext-summary"><div><small>KERNEL OBJETIVO</small><strong>Híbrido</strong><span>Inspirado en Windows NT</span></div><div><small>ARQUITECTURAS</small><strong>x86-64</strong><span>ARM64 posteriormente</span></div><div><small>BINARIOS</small><strong>PE32+</strong><span>Microsoft x64 ABI</span></div></div>
      <div class="ext-cards two"><div class="ext-card"><strong>Lenguaje del núcleo</strong><p>C23 y MASM exclusivamente para componentes fundamentales. Rust/C++ permitidos en periféricos.</p></div><div class="ext-card"><strong>Archivos y E/S</strong><p>NTFS nativo, Object Manager, IRP, Cache Manager y Overlapped I/O como objetivo.</p></div><div class="ext-card"><strong>Gráficos</strong><p>Compositor modular, NVIDIA prioritaria, Vulkan, OpenGL, Direct3D 12 y API propia.</p></div><div class="ext-card"><strong>Privilegios</strong><p>Rings 0/1/2/3 en x86-64 con limitaciones de aislamiento documentadas.</p></div></div>
      <div class="ext-section-title"><h3>Plataformas y licencias</h3></div><div class="ext-card"><p>Código propio MIT; dependencias con licencias compatibles y avisos legales. El fondo <code>Default.png</code> es un recurso aportado por el usuario y conserva sus derechos.</p></div>
      ${demoNotice('Los datos técnicos de esta vista son requisitos de diseño, no detecciones de tu hardware ni capacidades implementadas.')}</div>`;
  }
  const settingsNavCard=(title,desc,app)=>`<div class="setting-row"><div class="copy"><strong>${esc(title)}</strong><small>${esc(desc)}</small></div><button class="tool-btn" data-settings-open="${app}">Abrir panel ${ico('chevron-right')}</button></div>`;
  function extendedSettingsMarkup(tab){
    if(tab==='display')return `<div class="small-title">PANTALLAS</div><h2>Visualización</h2><p class="section-sub">Escalado por monitor y opciones de presentación para el compositor futuro.</p>
      ${settingCard('Pantalla principal',`<div class="display-diagram"><div class="display-screen primary"><span>1</span><small>3840 × 2160 · 4K</small></div><div class="display-screen"><span>2</span><small>1920 × 1080</small></div></div><p>Diseño de configuración para dos pantallas independientes. No se enumeran monitores reales.</p>`)}
      ${settingCard('Escalado y frecuencia',`<div class="setting-row"><div class="copy"><strong>Escalado lógico</strong><small>Control de referencia sin modificar el DPI real.</small></div><select class="select" data-sys-select="scale">${['100%','125%','150%','175%','200%'].map(x=>`<option ${sysOptions.scale===x?'selected':''}>${x}</option>`).join('')}</select></div><div class="setting-row"><div class="copy"><strong>Frecuencia</strong><small>Selección de ejemplo.</small></div><select class="select" data-sys-select="refresh">${['60 Hz','120 Hz','144 Hz','160 Hz','240 Hz'].map(x=>`<option ${sysOptions.refresh===x?'selected':''}>${x}</option>`).join('')}</select></div><div class="setting-row"><strong>HDR / VRR</strong>${pill('OBJETIVO DEL DRIVER')}</div>`)}${demoNotice('Esta configuración visual no altera la resolución, el escalado real, HDR o VRR del ordenador.')}`;
    if(tab==='users')return `<div class="small-title">IDENTIDAD</div><h2>Cuentas y sesiones</h2><p class="section-sub">Perfiles locales y configuración de acceso.</p>${settingCard('Sesión',settingsNavCard(activeUser().name,activeUser().role,'accounts'))}${settingCard('Bloqueo',`<div class="setting-row"><div class="copy"><strong>Política de bloqueo</strong><small>Preferencia de demostración.</small></div><select class="select" data-sys-select="screenLock">${['Manual','Tras 5 minutos','Tras 15 minutos','Al suspender'].map(x=>`<option ${sysOptions.screenLock===x?'selected':''}>${x}</option>`).join('')}</select></div><button class="tool-btn" data-settings-action="lock">${ico('lock')} Bloquear ahora</button>`)}${demoNotice('No se guardan contraseñas ni existen usuarios del sistema real.')}`;
    if(tab==='network')return `<div class="small-title">CONEXIONES</div><h2>Red e Internet</h2><p class="section-sub">Interfaces, DNS y conectividad del sistema.</p>${settingCard('Adaptadores',settingsNavCard('Estado de conexiones','Ethernet, Wi-Fi y Bluetooth','network'))}${settingCard('Resolución DNS',`<div class="setting-row"><div class="copy"><strong>Proveedor DNS</strong><small>Selección de ejemplo, no modifica el PC.</small></div><select class="select" data-sys-select="dns">${['Automático (DHCP)','DNS cifrado (DoH)','DNS seguro (DoT)','Manual'].map(x=>`<option ${sysOptions.dns===x?'selected':''}>${x}</option>`).join('')}</select></div>`)}${demoNotice()}`;
    if(tab==='devices')return `<div class="small-title">HARDWARE</div><h2>Dispositivos</h2><p class="section-sub">Hardware, controladores y dispositivos conectados.</p>${settingCard('Administrador de dispositivos',settingsNavCard('Dispositivos detectados','Categorías, estado y drivers de demostración','devices'))}${settingCard('Pantallas',settingsNavCard('Monitor y adaptadores gráficos','Resolución, escalado y VRR como objetivos','system'))}`;
    if(tab==='sound')return `<div class="small-title">SALIDA Y ENTRADA</div><h2>Sonido</h2><p class="section-sub">Rutas de audio y niveles de volumen.</p>${settingCard('Salida',`<div class="setting-row"><div class="copy"><strong>Dispositivo de salida</strong><small>Dispositivos virtuales</small></div><select class="select" data-sys-select="output">${['Altavoces','Auriculares','HDMI / DisplayPort'].map(x=>`<option ${sysOptions.output===x?'selected':''}>${x}</option>`).join('')}</select></div><div class="setting-row"><strong>Volumen</strong><input type="range" id="sys-volume" min="0" max="100" value="${sysOptions.volume}"><span id="sys-volume-value" class="pill">${sysOptions.volume}%</span></div>`)}${demoNotice('La maqueta no reproduce sonido ni cambia el volumen del ordenador.')}`;
    if(tab==='power')return `<div class="small-title">RENDIMIENTO Y ENERGÍA</div><h2>Energía</h2><p class="section-sub">Perfiles y políticas de ahorro de energía.</p>${settingCard('Plan de energía',`<div class="setting-row"><div class="copy"><strong>Perfil</strong><small>Compromiso entre rendimiento y autonomía.</small></div><select class="select" data-sys-select="power">${['Máximo rendimiento','Equilibrado','Ahorro de energía'].map(x=>`<option ${sysOptions.power===x?'selected':''}>${x}</option>`).join('')}</select></div><div class="setting-row"><div class="copy"><strong>Suspensión</strong><small>Inactividad antes de suspender.</small></div><select class="select" data-sys-select="sleep">${['Nunca','5 minutos','15 minutos','30 minutos'].map(x=>`<option ${sysOptions.sleep===x?'selected':''}>${x}</option>`).join('')}</select></div>`)}${demoNotice('Las preferencias son ilustrativas; no modifican energía, batería ni suspensión real.')}`;
    if(tab==='privacy')return `<div class="small-title">SEGURIDAD</div><h2>Privacidad y permisos</h2><p class="section-sub">Aplicaciones, accesos y registros.</p>${settingCard('Privacidad',settingsToggleExtended('Permitir micrófono','microphone')+settingsToggleExtended('Permitir cámara','camera')+settingsToggleExtended('Acceso a ubicación','location')+settingsToggleExtended('Mostrar notificaciones','notifications'))}${settingCard('Protección',settingsNavCard('Firewall y auditoría','Tokens, ACL y mecanismos de protección','security'))}${demoNotice()}`;
    if(tab==='applications')return `<div class="small-title">SOFTWARE</div><h2>Aplicaciones</h2><p class="section-sub">Instalación, componentes y permisos.</p>${settingCard('Software',settingsNavCard('Paquetes instalados y disponibles',`${packages.filter(p=>p.installed).length} instalados · LPM conceptual`,'packages'))}${settingCard('Servicios',settingsNavCard('Servicios del sistema',`${services.filter(s=>s.running).length} activos`,'services'))}`;
    if(tab==='update')return `<div class="small-title">MANTENIMIENTO</div><h2>Actualizaciones</h2><p class="section-sub">Canales y revisión de versiones.</p>${settingCard('Configuración',settingsToggleExtended('Buscar actualizaciones automáticamente','updatesAuto')+settingsNavCard('Historial y recuperación','Ver paquetes y etapas de actualización','updates'))}${demoNotice()}`;
    if(tab==='time')return `<div class="small-title">REGIÓN</div><h2>Idioma y hora</h2><p class="section-sub">Idiomas, formatos regionales y zona horaria.</p>${settingCard('Regional',`<div class="setting-row"><div class="copy"><strong>Idioma principal</strong></div><select class="select" data-sys-select="language">${['Español (España)','English (United Kingdom)','English (United States)'].map(x=>`<option ${sysOptions.language===x?'selected':''}>${x}</option>`).join('')}</select></div><div class="setting-row"><strong>Zona horaria</strong><select class="select" data-sys-select="timezone">${['Europe/Madrid','Europe/London','UTC','America/New_York'].map(x=>`<option ${sysOptions.timezone===x?'selected':''}>${x}</option>`).join('')}</select></div>`)}${demoNotice('La interfaz permanece en español; estos valores son de referencia para la futura localización nativa.')}`;
    return null;
  }
  function settingsToggleExtended(title,key){return `<div class="setting-row"><div class="copy"><strong>${esc(title)}</strong><small>Configuración ilustrativa de Lúmira.</small></div><button class="switch ${sysOptions[key]?'on':''}" data-sys-toggle="${key}" aria-pressed="${sysOptions[key]}"></button></div>`}
  function wireExtendedSettings(body){
    body.querySelectorAll('[data-settings-open]').forEach(b=>b.onclick=()=>openApp(b.dataset.settingsOpen));
    body.querySelectorAll('[data-sys-select]').forEach(b=>b.onchange=e=>setSysOption(b.dataset.sysSelect,e.target.value));
    body.querySelectorAll('[data-sys-toggle]').forEach(b=>b.onclick=()=>setSysOption(b.dataset.sysToggle,!sysOptions[b.dataset.sysToggle]));
    const vol=body.querySelector('#sys-volume');if(vol)vol.oninput=e=>{sysOptions.volume=Number(e.target.value);persistModel('sysOptions',sysOptions);body.querySelector('#sys-volume-value').textContent=e.target.value+'%';$('volume').value=e.target.value;$('volume-output').textContent=e.target.value+'%'};
    const lock=body.querySelector('[data-settings-action="lock"]');if(lock)lock.onclick=lockScreen;
  }
  function initialiseExtendedShell(){
    if(!accounts.some(a=>a.id===activeUserId))activeUserId=accounts[0].id;
    const existing=fs['C:\\Users\\Raul\\Documents\\Arquitectura.md'];
    if(existing&&!fs['C:\\Users\\Raul\\Documents\\Bienvenido.txt'])fs['C:\\Users\\Raul\\Documents\\Bienvenido.txt']={kind:'text',content:'Bienvenido a Lúmira Shell 0.8.\\n',modified:new Date().toLocaleDateString('es-ES')};
    for(const user of accounts)ensureHome(user);
    configureUserPaths();refreshUserButton();
    document.querySelectorAll('[data-control="wifi"]').forEach(b=>b.classList.toggle('on',!!sysOptions.wifi));
    document.querySelectorAll('[data-control="bluetooth"]').forEach(b=>b.classList.toggle('on',!!sysOptions.bluetooth));
    $('volume').value=sysOptions.volume;$('volume-output').textContent=sysOptions.volume+'%';
    $('volume').oninput=e=>{sysOptions.volume=Number(e.target.value);persistModel('sysOptions',sysOptions);$('volume-output').textContent=e.target.value+'%'};
    // Clearly distinguish account switching from real authentication/permissions.
    $('launcher-lock').title='Bloquea la maqueta y muestra el selector de cuentas';
  }

  initialiseExtendedShell();
  // A quiet startup: no welcome slogan or automatic windows obscuring the wallpaper.
  refreshTaskbar();renderLauncher();
})();
