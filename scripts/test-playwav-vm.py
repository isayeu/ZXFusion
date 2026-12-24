#!/usr/bin/env python3
"""VM smoke test: synthetic PCM fixtures, SSH PLAYWAV and QEMU WAV capture.

Requires a built image and free VM ports. Uses the development zx account.
Generated input files, recordings and results remain under build/pcm-vm-test.
"""
import pathlib, wave, math, subprocess, os, socket, time, json, struct
root=pathlib.Path(__file__).resolve().parents[1]; os.chdir(root); out=root/'build/pcm-vm-test'; ask=out/'askpass'; out.mkdir(parents=True, exist_ok=True)
ask.write_text('#!/bin/sh\nprintf zx\n'); ask.chmod(0o700)
env=dict(os.environ,DISPLAY=':0',SSH_ASKPASS=str(ask),SSH_ASKPASS_REQUIRE='force')
results=[]

def trunc_div(a,b):
 return -((-a)//b) if a<0 else a//b

def fir_coeffs():
 src=(root/'src/user/playwav.c').read_text()
 block=src.split('playwav_fir[PLAYWAV_FIR_TAPS] = {',1)[1].split('};',1)[0]
 return [int(x) for x in block.replace('\n',' ').split(',') if x.strip()]

def lowpass(samples):
 coeffs=fir_coeffs(); taps=len(coeffs); hist=[0]*taps; pos=0; primed=False; out=[]
 for x in samples:
  if not primed:
   hist=[x]*taps; pos=0; primed=True
  hist[pos]=x; total=0; index=pos
  for j in range(taps):
   total+=coeffs[j]*hist[index]
   index=index-1 if index>0 else taps-1
  pos=(pos+1)%taps
  out.append(trunc_div(total+16384,32768) if total>=0 else -trunc_div(-total+16384,32768))
 return out

def resample(src,rate):
 n=len(src); count=n*44100//rate; out=[]; last=(n-1)*44100
 for k in range(count):
  value=k*rate
  if value>last:
   out.append(src[n-1]); continue
  index=value//44100; rem=value%44100
  if rem==0:
   out.append(src[index]); continue
  a=src[index]; b=src[index+1]; scaled=(b-a)*rem
  rounded=trunc_div(scaled+22050,44100) if scaled>=0 else -trunc_div(-scaled+22050,44100)
  out.append(a+rounded)
 return out

for bits,rate,ch in [(8,22050,1),(24,48000,2),(8,48000,2),(24,22050,1),(32,44100,1)]:
 name=f'{bits}-{rate}-{ch}'; folder=out/name; folder.mkdir(exist_ok=True)
 data=bytearray()
 for i in range(rate):
  x=int(8192*math.sin(2*math.pi*440*i/rate)) if rate//10<=i<9*rate//10 else 0
  sample=bytes([128+x//256]) if bits==8 else (x*256).to_bytes(3,'little',signed=True) if bits==24 else (x*65536).to_bytes(4,'little',signed=True)
  data.extend(sample*ch)
 with wave.open(str(folder/'PCMTEST.WAV'),'wb') as w: w.setparams((ch,bits//8,rate,0,'NONE','')); w.writeframes(data)
 capture=out/(name+'-capture.wav'); qmp=out/(name+'.sock')
 venv=dict(env,HEADLESS='1',ZXFUSION_VDISK_DIR=str(folder),ZXFUSION_AUDIO_DRIVER='wav',ZXFUSION_AUDIO_WAV=str(capture),ZXFUSION_QMP_SOCKET=str(qmp))
 log=open(out/(name+'-qemu.log'),'w'); vm=subprocess.Popen(['scripts/run-qemu.sh','build/ZXFusion.img'],env=venv,stdout=log,stderr=log)
 replies=[]
 try:
  time.sleep(5)
  if vm.poll() is not None: raise RuntimeError('VM failed to start; inspect QEMU log')
  for repeat in range(2):
   r=subprocess.run(['ssh','-o','StrictHostKeyChecking=no','-o','UserKnownHostsFile=/tmp/zx-known-hosts','-p','2322','zx@127.0.0.1','playwav'],env=env,capture_output=True,timeout=15)
   reply=r.stdout.decode(); replies.append(reply)
   print(name,repeat,r.returncode,reply.strip(),flush=True)
   time.sleep(.5)
 finally:
  try:
   s=socket.socket(socket.AF_UNIX); s.settimeout(3); s.connect(str(qmp)); s.recv(4096)
   s.sendall(b'{"execute":"qmp_capabilities"}\n'); s.recv(4096); s.sendall(b'{"execute":"quit"}\n'); s.recv(4096); s.close()
  except OSError: vm.terminate()
  vm.wait(timeout=10); log.close()
 b=capture.read_bytes()[44:]; n=len(b)//4; v=struct.unpack('<'+'h'*(n*2),b[:n*4]); left=v[::2]; right=v[1::2]
 # Independent output-time reference: 48 kHz uses the same Q15 anti-alias FIR
 # as PLAYWAV, and all rates use linear interpolation to 44.1 kHz.
 samples=[]
 for i in range(rate):
  p=i*ch*(bits//8)
  samples.append((data[p]-128)*256 if bits==8 else int.from_bytes(data[p+1:p+3] if bits==24 else data[p+2:p+4],'little',signed=True))
 converted=resample(lowpass(samples) if rate==48000 else samples,rate)
 active=[i for i,x in enumerate(left) if abs(x)>256]; groups=[]
 for i in active:
  if not groups or i-groups[-1][-1]>1000: groups.append([i])
  else: groups[-1].append(i)
 # QEMU's WAV backend can insert leading, inter-playback or underrun silence
 # gaps. Strip long silent runs from both sides; the remaining tone streams
 # must still match sample-for-sample.
 def tone_stream(stream):
  result=[]; zeros=[]
  for x in stream:
   if abs(x)<=256:
    zeros.append(x)
   else:
    if len(zeros)>64: zeros=[]
    result.extend(zeros); zeros=[]
    result.append(x)
  if len(zeros)<=64: result.extend(zeros)
  return result
 reference=tone_stream(converted)*2; captured=tone_stream(left)
 mismatches=sum(a!=b for a,b in zip(captured,reference))
 result=dict(case=name,complete=[('playback complete' in x) for x in replies],frames=n,reference_mismatches=mismatches,peak=max(map(abs,left),default=0),channels_equal=left==right,segments=[dict(start=g[0]/44100,duration=(g[-1]-g[0]+1)/44100) for g in groups])
 results.append(result); print(json.dumps(result),flush=True)
 (out/'results.json').write_text(json.dumps(results,indent=2))
 assert all(result['complete']) and result['channels_equal'], result
 assert len(captured)==len(reference) and mismatches == 0, result
 assert 7900 <= result['peak'] <= 8300, result
 assert n / 44100 < 5.0, result
print('PCM VM: five formats, ten playbacks and DMA restart passed')
ask.unlink()
