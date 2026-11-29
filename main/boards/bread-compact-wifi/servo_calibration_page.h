#pragma once

constexpr char kServoCalibrationPage[] = R"HTML(<!doctype html>
<html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>舵机角度校准</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#eff4f2;color:#183730;font:16px/1.6 "Source Sans 3",system-ui,sans-serif}
main{max-width:32rem;margin:6vh auto;padding:1.5rem}h1{font-size:1.8rem;margin:0}
form{background:white;border-radius:16px;padding:1.2rem}label{display:block;font-weight:600;margin-bottom:.25rem}
.row{display:flex;gap:.7rem;margin-bottom:1.2rem}input,button{font:inherit;border:1px solid #9ab4aa;border-radius:8px;padding:.65rem}
input{width:50%;flex:1}button{color:#174f42;background:#e8f2ee;cursor:pointer}
#save{width:100%;background:#125d4a;color:white}fieldset{border:0;margin:0;padding:0}output{display:block;margin-top:.7rem}
</style>
<main><h1>舵机角度校准</h1><p>先试中位，再试开灯和关灯。试按后舵臂会回到填写的中位。</p>
<form><fieldset disabled>
<label for="center">初始角度（回中）</label><div class="row"><input id="center" type="number" min="0" max="180" step="1" required><button value="center">试中位</button></div>
<label for="on">开灯角度</label><div class="row"><input id="on" type="number" min="0" max="180" step="1" required><button value="on">试开灯</button></div>
<label for="off">关灯角度</label><div class="row"><input id="off" type="number" min="0" max="180" step="1" required><button value="off">试关灯</button></div>
<button id="save" value="save">保存并应用</button></fieldset><output aria-live="polite">正在读取已保存的角度…</output></form></main>
<script>
const form=document.querySelector('form'), fields=form.querySelector('fieldset'), status=form.querySelector('output');
const keys=['center','on','off'];
async function load(){
  try{
    const response=await fetch('/angles',{cache:'no-store'});
    if(!response.ok) throw Error();
    const angles=await response.json();
    for(const key of keys) document.getElementById(key).value=angles[key];
    fields.disabled=false;status.textContent='';
  }catch{status.textContent='读取失败，请检查 Wi-Fi 后刷新页面。'}
}
form.onsubmit=async event=>{
  event.preventDefault();
  if(!event.submitter)return;
  const action=event.submitter.value;
  const data={action};
  for(const key of keys)data[key]=document.getElementById(key).valueAsNumber;
  fields.disabled=true;
  try{
    const response=await fetch('/angles',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(data)});
    status.textContent=await response.text();
  }catch{status.textContent='连接中断，请刷新查看已保存的角度。'}
  finally{fields.disabled=false;}
};
load();
</script></html>)HTML";
