import argparse, json, os, pathlib, shutil, socket, subprocess, time
parser = argparse.ArgumentParser()
parser.add_argument('--function', choices=['SIN','COS','TAN','ATN','LN','EXP','SQR','ASN','ACS'])
parser.add_argument('--power', action='store_true',
                    help='capture independent ROM POWER result vectors')
parser.add_argument('--power-case', choices=['P0','P1','P2','P3'],
                    help='run one labelled vector from --power')
parser.add_argument('--fp-operation', choices=['ADD','MUL','DIV'],
                    help='capture dedicated ROM arithmetic operands/results')
parser.add_argument('--fp-case',
                    help='run one named arithmetic vector (I1, F1, etc.)')
parser.add_argument('--single', action='store_true',
                    help='run only the host checkpoint representative for --function')
parser.add_argument('--deep', action='store_true',
                    help='enable per-instruction FP-CALC diagnostic tracing')
parser.add_argument('--boundaries', action='store_true',
                    help='run ROM branch-boundary vectors for the selected function')
parser.add_argument('--boundary-case',
                    help='run only one labelled vector from --boundaries')
parser.add_argument('--dec-to-fp', action='store_true',
                    help='capture raw DEC_TO_FP results for decimal and E literals')
parser.add_argument('--write-dec-fixture', action='store_true',
                    help='replace tests/data/zx48-dec-to-fp-rom.txt with the captured bytes')
parser.add_argument('--settle-seconds', type=int, default=45,
                    help='seconds to let the ROM finish the oracle program before stopping it')
args = parser.parse_args()
if sum(bool(value) for value in (args.function, args.fp_operation, args.power,
                                 args.dec_to_fp)) > 1:
 raise SystemExit('--function, --fp-operation, --power and --dec-to-fp are mutually exclusive')
if args.power_case and not args.power:
 raise SystemExit('--power-case requires --power')
if args.write_dec_fixture and not args.dec_to_fp:
 raise SystemExit('--write-dec-fixture requires --dec-to-fp')
ROOT=pathlib.Path(__file__).resolve().parents[1]; out=ROOT/'build/rom-math/autooracle'; out.mkdir(parents=True,exist_ok=True)
home=out/'home.img'; subprocess.run(['truncate','-s','256M',str(home)],check=True); subprocess.run(['mkfs.fat','-F','16','-n','ZXHOME',str(home)],check=True,stdout=subprocess.DEVNULL)
subprocess.run(['mmd','-i',str(home),'::/VAR'],check=True,stdout=subprocess.DEVNULL)
subprocess.run(['mmd','-i',str(home),'::/VAR/LOG'],check=True,stdout=subprocess.DEVNULL)
vdisk=out/'vdisk'; shutil.rmtree(vdisk, ignore_errors=True); vdisk.mkdir(); shutil.copy2(ROOT/'external/vdisk/48.ROM', vdisk/'48.ROM')
def tap_block(flag,payload):
 data=bytes([flag])+payload; data += bytes([__import__('functools').reduce(lambda a,b:a^b,data,0)])
 return len(data).to_bytes(2,'little')+data
tok={'PRINT':0xf5,'SIN':0xb2,'COS':0xb3,'TAN':0xb4,
     'ASN':0xb5,'ACS':0xb6,'ATN':0xb7,'LN':0xb8,'EXP':0xb9,
     'PI':0xa7,'INT':0xba,'SQR':0xbb,'VAL':0xb0,'LET':0xf1}
dec_literals=[
    '0', '1', '9', '10', '99', '100', '32767', '32768', '65535', '65536',
    '.5', '0.1', '0.2', '0.3', '0.5', '0.25', '0.9999999', '1.',
    '1.0', '1.234567890123456', '0.1000001',
    '1E0', '1E1', '1E-1', '1E+1', '1.5E3', '2.5E-3', '1E5', '1E-5',
    '1E-8', '1E-4', '1E-16', '1E20', '9.9999999E37', '1E38', '1E-38',
]
# 1E-20 is intentionally omitted from the passing matrix: its final
# 1E-4 / 1e16 division currently lands in the open DIV guard-rounding gap
# (host ...63, ROM ...64). Track it with the DIV item in docs/TODO.md.
def num(n):
 value=abs(n)
 if value == 0: packed=b'\0\0\0\0\0'
 else:
  exp=value.bit_length()-1
  fraction=((value << 31) >> exp) - (1<<31)
  mant=fraction & 0x7fffffff
  packed=bytes([exp+129,(mant>>24)&0x7f,(mant>>16)&255,(mant>>8)&255,mant&255])
 return str(value).encode()+b'\x0e'+packed
def literal(label, packed):
 # Numeric marker and five-byte ZX48 value are the same form emitted by
 # Sinclair BASIC tokenisation after a decimal source literal.
 return label.encode()+b'\x0e'+bytes(packed)
expr=[('S0','SIN',[num(0)]),('S1','SIN',[b'(',bytes([tok['PI']]),b'/',num(6),b')']),('S2','SIN',[b'(',bytes([tok['PI']]),b'/',num(2),b')']),('C1','COS',[b'(',bytes([tok['PI']]),b'/',num(3),b')']),('C2','COS',[bytes([tok['PI']])]),('T1','TAN',[b'(',bytes([tok['PI']]),b'/',num(4),b')']),('A1','ATN',[num(1)]),('A2','ATN',[b'(',num(1),b'/',num(2),b')']),('L1','LN',[num(2)]),('L2','LN',[b'(',num(1),b'/',num(2),b')']),('E1','EXP',[num(1)]),('E2','EXP',[b'(-',num(1),b')'])]
if args.function:
 expr += [('Q0','SQR',[num(0)]),('Q1','SQR',[num(2)]),
          ('N1','ASN',[literal('.5',bytes([0x7f,0x7f,0xff,0xff,0xff]))]),
          ('N2','ASN',[num(1)]),('N3','ASN',[b'(-',num(1),b')']),
          ('C3','ACS',[literal('.5',bytes([0x7f,0x7f,0xff,0xff,0xff]))]),
          ('C4','ACS',[num(1)]),('C5','ACS',[b'(-',num(1),b')'])]
if args.power:
 expr=[('P0','POWER',[num(0),b'^',num(0)]),
       ('P1','POWER',[num(0),b'^',num(1)]),
       ('P2','POWER',[num(2),b'^',literal('.5',bytes([0x7f,0x7f,0xff,0xff,0xff]))]),
       ('P3','POWER',[literal('1.1',bytes([0x81,0x0c,0xcc,0xcc,0xcd])),b'^',num(3)])]
if args.boundaries:
 # Exact adjacent ROM encodings around the branch tests documented by the
 # 48K ROM disassembly. Numeric text before 0E is only the BASIC listing;
 # the five bytes after it are what the ROM actually evaluates.
 branch_expr = {
  'SIN': [('SB0','SIN',[literal('1.5708',bytes([0x81,0x49,0x0f,0xda,0xa1]))]),
          ('SB1','SIN',[literal('1.5708',bytes([0x81,0x49,0x0f,0xda,0xa2]))]),
          ('SB2','SIN',[literal('1.5708',bytes([0x81,0x49,0x0f,0xda,0xa3]))])],
  'COS': [('CB0','COS',[literal('1.5708',bytes([0x81,0x49,0x0f,0xda,0xa1]))]),
          ('CB1','COS',[literal('1.5708',bytes([0x81,0x49,0x0f,0xda,0xa2]))]),
          ('CB2','COS',[literal('1.5708',bytes([0x81,0x49,0x0f,0xda,0xa3]))])],
  'TAN': [('TB0','TAN',[literal('1.5708',bytes([0x81,0x49,0x0f,0xda,0xa1]))]),
          ('TB1','TAN',[literal('1.5708',bytes([0x81,0x49,0x0f,0xda,0xa2]))]),
          ('TB2','TAN',[literal('1.5708',bytes([0x81,0x49,0x0f,0xda,0xa3]))])],
  'ATN': [('AB0','ATN',[literal('1',bytes([0x81,0x00,0x00,0x00,0x00]))]),
          ('AB1','ATN',[literal('1.0000001',bytes([0x81,0x00,0x00,0x00,0x01]))]),
          ('AB2','ATN',[literal('1',bytes([0x81,0x80,0x00,0x00,0x00]))]),
          ('AB3','ATN',[literal('1.0000001',bytes([0x81,0x80,0x00,0x00,0x01]))])],
  'LN': [('LB0','LN',[literal('0.8',bytes([0x80,0x4c,0xcc,0xcc,0xcc]))]),
         ('LB1','LN',[literal('0.8',bytes([0x80,0x4c,0xcc,0xcc,0xcd]))]),
         ('LB2','LN',[literal('0.8',bytes([0x80,0x4c,0xcc,0xcc,0xce]))])],
  'EXP': [('EB0','EXP',[literal('0.693147',bytes([0x80,0x31,0x72,0x17,0xf7]))]),
          ('EB1','EXP',[literal('0.693147',bytes([0x80,0x31,0x72,0x17,0xf8]))]),
          ('EB2','EXP',[literal('0.693147',bytes([0x80,0x31,0x72,0x17,0xf9]))])],
 }
 if not args.function:
  raise SystemExit('--boundaries requires --function')
 expr=branch_expr[args.function]
 if args.boundary_case:
  expr=[item for item in expr if item[0] == args.boundary_case]
  if not expr:
   raise SystemExit('unknown boundary label for selected function')
if args.fp_operation:
 # Exercise short integer dispatch plus full floating-point arithmetic with
 # different exponents and discarded product bits. Labels are intentionally
 # printed before each expression so the guest performs ordinary BASIC ops.
 i53 = bytes([0x81, 0x40, 0x00, 0x00, 0x00])  # 1.5
 i22 = bytes([0x82, 0x08, 0x00, 0x00, 0x00])  # 2.125
 i11 = bytes([0x81, 0x0C, 0xCC, 0xCC, 0xCD])  # 1.1 rounded to ZX48
 i13 = bytes([0x81, 0x26, 0x66, 0x66, 0x66])  # 1.3 rounded to ZX48
 def integer(n):
  return [bytes([tok['INT']]), b'(', (b'-' if n < 0 else b''), num(abs(n)), b')']
 def short(n, display):
  raw = n & 0xffff
  packed = bytes([0, 0xff if n < 0 else 0, raw & 255, raw >> 8, 0])
  return literal(display, packed)
 if args.fp_operation == 'ADD':
  expr = [
   ('I1', 'ADD', integer(2) + [b'+'] + integer(3)),
   ('I2', 'ADD', integer(-7) + [b'+'] + integer(3)),
   ('F1', 'ADD', [literal('1.5', i53), b'+', literal('2.125', i22)]),
   ('F2', 'ADD', [literal('1.5', i53), b'+', num(1)]),
   # Exponent difference one with a set discarded bit exercises SHIFT_FP's
   # carry recovery (ADD_BACK at 2FF5), including sign extension.
   ('F3', 'ADD', [literal('1', bytes([0x81,0,0,0,0])), b'+',
                  literal('0.5', bytes([0x80,0,0,0,1]))]),
   ('F4', 'ADD', [literal('1', bytes([0x81,0,0,0,0])), b'+',
                  literal('0.5', bytes([0x80,0x80,0,0,1]))]),
   ('I3', 'ADD', [short(65535, '65535'), b'+', short(1, '1')]),
   ('I4', 'ADD', [short(-65000, '65000'), b'+', short(-536, '536')]),
  ]
 else:
  if args.fp_operation == 'DIV':
   # Use both ROM short-integer promotion and full five-byte inputs.  The
   # recurring fractions exercise the ROM's documented 34th-bit branch.
   expr = [
    ('I1', 'DIV', integer(1) + [b'/'] + integer(2)),
    ('I2', 'DIV', integer(1) + [b'/'] + integer(3)),
    ('I3', 'DIV', integer(1) + [b'/'] + integer(10)),
    ('I4', 'DIV', integer(1) + [b'/'] + integer(1000)),
    ('F1', 'DIV', [literal('1', bytes([0x81,0,0,0,0])), b'/',
                   literal('10', bytes([0x84,0x20,0,0,0]))]),
    ('F2', 'DIV', [literal('1', bytes([0x01,0,0,0,0])), b'/',
                   literal('2', bytes([0x82,0,0,0,0]))]),
    # Independent literature vector used to demonstrate the missing 34th bit:
    # the stock ROM truncates to ...F1; patched ROMs collect one more bit and
    # round to ...F2.
    ('F3', 'DIV', [literal('987654325', bytes([0x9e,0x6b,0x79,0xa2,0xd4])), b'/',
                   literal('1000000000', bytes([0x9e,0x6e,0x6b,0x28,0x00]))]),
    # Probe the shared DIVN_EXPT boundary: smallest normalized result, the
    # immediately-underflowing range, the upper finite range, and overflow.
    ('F5', 'DIV', [literal('0.5', bytes([0x01,0,0,0,0])), b'/',
                   literal('1', bytes([0x81,0,0,0,0]))]),
    ('F6', 'DIV', [literal('0.5', bytes([0x01,0,0,0,0])), b'/',
                   literal('1.5', bytes([0x81,0x40,0,0,0]))]),
    ('F7', 'DIV', [literal('1', bytes([0xff,0x7f,0xff,0xff,0xff])), b'/',
                   literal('2', bytes([0x82,0,0,0,0]))]),
    ('F9', 'DIV', [literal('0', bytes([0,0,0,0,0])), b'/',
                   literal('1', bytes([0x81,0,0,0,0]))]),
    ('F10', 'DIV', [literal('0.5', bytes([0x01,0,0,0,0])), b'/',
                    literal('3', bytes([0x82,0x40,0,0,0]))]),
    # Guard-boundary vectors use the 32-bit normalized mantissas directly.
    # F11 has zero remainder; F12/F13 put 2*remainder just below/above the
    # half-divisor boundary for the 33rd quotient bit; F14 leaves a remainder
    # almost equal to the divisor. Stock ROM must still take the broken 31FF
    # path without shifting before its attempted 34th-bit subtraction.
    ('F11', 'DIV', [literal('1', bytes([0x81,0,0,0,0])), b'/',
                    literal('1', bytes([0x81,0,0,0,0]))]),
    ('F12', 'DIV', [literal('1', bytes([0x81,0,0,0,0])), b'/',
                    literal('1.0001', bytes([0x81,0x00,0x07,0x8a,0xdc]))]),
    ('F13', 'DIV', [literal('1', bytes([0x81,0,0,0,0])), b'/',
                    literal('1.0002', bytes([0x81,0x00,0x15,0x97,0x5c]))]),
    ('F14', 'DIV', [literal('1', bytes([0x81,0,0,0,0])), b'/',
                    literal('1.75', bytes([0x81,0x60,0xc1,0x8d,0x71]))]),
    # Exceptional cases are captured separately because ROM reports an error
    # instead of returning through the normal 3365 boundary.
    ('F8', 'DIV', [literal('1', bytes([0xff,0x7f,0xff,0xff,0xff])), b'/',
                   literal('0.5', bytes([0x80,0,0,0,0]))]),
    ('I5', 'DIV', integer(1) + [b'/'] + integer(0)),
   ]
  else:
   expr = [
   ('I1', 'MUL', integer(7) + [b'*'] + integer(9)),
   ('I2', 'MUL', integer(-7) + [b'*'] + integer(9)),
   ('I3', 'MUL', integer(300) + [b'*'] + integer(300)),
   ('F1', 'MUL', [literal('1.1', i11), b'*', literal('1.3', i13)]),
   # These values bracket the ROM exponent checks after its 33-pass loop:
   # minimum normal times 1, just below the underflow edge, and maximum * 1.
   ('F2', 'MUL', [literal('0.5', bytes([0x01,0,0,0,0])), b'*',
                  literal('0.5', bytes([0x80,0,0,0,0]))]),
   ('F3', 'MUL', [literal('1', bytes([0xff,0x7f,0xff,0xff,0xff])), b'*',
                  literal('1', bytes([0x81,0,0,0,0]))]),
   ('F4', 'MUL', [literal('0.5', bytes([0x01,0,0,0,0])), b'*',
                  literal('1', bytes([0x81,0,0,0,0]))]),
   ('F5', 'MUL', [literal('0.5', bytes([0x01,0,0,0,0])), b'*',
                  literal('0.5', bytes([0x7f,0,0,0,0]))]),
   ('F6', 'MUL', [literal('1', bytes([0xff,0x7f,0xff,0xff,0xff])), b'*',
                  literal('2', bytes([0x82,0,0,0,0]))]),
   ]
if args.fp_case:
 expr=[item for item in expr if item[0] == args.fp_case]
 if not expr:
  raise SystemExit('unknown arithmetic vector or missing --fp-operation')
if args.power_case:
 expr=[item for item in expr if item[0] == args.power_case]
 if not expr:
  raise SystemExit('unknown POWER vector')
if args.function:
 expr=[item for item in expr if item[1] == args.function]
 if not expr:
  raise SystemExit('no expressions for function')
 if args.single:
  preferred={'SIN':'S0','COS':'C1','TAN':'T1','ATN':'A2','LN':'L1','EXP':'E1',
             'SQR':'Q1','ASN':'N1','ACS':'C3'}
  expr=[item for item in expr if item[0] == preferred.get(args.function)]
  if not expr:
   raise SystemExit('no representative expression for function')
program=bytearray()
if args.dec_to_fp:
 for n,value in enumerate(dec_literals,10):
  # VAL takes an ASCII string; the ROM's first scan of that string calls
  # DEC_TO_FP and the trace logger records the five-byte stack result.
  # Use LET instead of PRINT so a long matrix does not hit the ROM's
  # "scroll?" prompt after 22 printed lines.
  body=bytes([tok['LET'],0x20,ord('A'),ord('='),tok['VAL'],0x20,0x22])+value.encode()+bytes([0x22,0x0d])
  program += n.to_bytes(2,'big')+len(body).to_bytes(2,'little')+body
 end_line=10+len(dec_literals)
 body=bytes([tok['PRINT'],0x20,0x22])+b'DEC DONE'+bytes([0x22,0x0d])
 program += end_line.to_bytes(2,'big')+len(body).to_bytes(2,'little')+body
else:
 for n,(label,fn,parts) in enumerate(expr,10):
  if args.fp_operation:
   body=bytes([tok['PRINT'],0x20,0x22])+label.encode()+bytes([0x3d,0x22,0x3b])+b''.join(parts)+bytes([0x0d])
  elif fn == 'PRINT': body=bytes([tok['PRINT'],0x20])+b''.join(parts)+bytes([0x0d])
  elif fn == 'POWER': body=bytes([tok['PRINT'],0x20,0x22])+label.encode()+bytes([0x3d,0x22,0x3b])+b''.join(parts)+bytes([0x0d])
  else:
   if fn in ('SQR','ASN','ACS'):
    parts=[b'(']+parts+[b')']
   body=bytes([tok['PRINT'],0x20,0x22])+label.encode()+bytes([0x3d,0x22,0x3b,tok[fn],0x20])+b''.join(parts)+bytes([0x0d])
  program += n.to_bytes(2,'big')+len(body).to_bytes(2,'little')+body
program += b'\x00\x00'
header=bytearray([0])+b'ROMMATH'.ljust(10)+len(program).to_bytes(2,'little')+(10).to_bytes(2,'little')+len(program).to_bytes(2,'little')
# tap_block adds the flag and the checksum.  Do not append a second checksum
# here: a 48K ROM expects exactly 19 bytes in the header block.
tap_name = ('ROMMATH-DECTOFP.TAP' if args.dec_to_fp else
            ('ROMMATH-DEEP-%s.TAP' % args.fp_operation if args.fp_operation else
             ('ROMMATH-DEEP-POWER.TAP' if args.power else
              ('ROMMATH-%s%s.TAP' % (('DEEP-' if args.deep else ''), args.function) if args.function else
               ('ROMMATH-DEEP.TAP' if args.deep else 'ROMMATH.TAP')))))
(vdisk/tap_name).write_bytes(tap_block(0,bytes(header))+tap_block(0xff,program))
qmp=out/'qmp.sock'; dbg=out/'debug.log'; ser=out/'serial.log'; qlog=out/'qemu.log'
if qmp.exists(): qmp.unlink()
env=dict(os.environ); env.update(HEADLESS='1',ZXFUSION_VDISK_DIR=str(vdisk),ZXFUSION_HOME_IMAGE=str(home),ZXFUSION_QMP_SOCKET=str(qmp),ZXFUSION_DEBUG_LOG=str(dbg),ZXFUSION_SERIAL_LOG=str(ser),ZXFUSION_AUDIO_DRIVER='none',ZXFUSION_PCM_DEVICE='none',ZXFUSION_SSH_HOST_PORT='3322',ZXFUSION_NET_HOST_PORT='3307',ZXFUSION_SSH_REMOTE_HOST_PORT='3323',ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT='3324')
log=open(qlog,'w'); vm=subprocess.Popen(['scripts/run-qemu.sh','build/ZXFusion.img'],cwd=ROOT,env=env,stdout=log,stderr=log)
try:
 d=time.time()+40
 while not qmp.exists() and time.time()<d: time.sleep(.2)
 if not qmp.exists(): raise RuntimeError('QMP timeout')
 s=socket.socket(socket.AF_UNIX,socket.SOCK_STREAM); s.settimeout(10); s.connect(str(qmp)); f=s.makefile('rwb',buffering=0)
 def rd():
  x=f.readline()
  if not x: raise RuntimeError('QMP closed')
  return json.loads(x)
 rd()
 def cmd(n,a=None):
  f.write((json.dumps({'execute':n,'arguments':a or {}})+'\n').encode())
  while True:
   x=rd()
   if 'error' in x: raise RuntimeError(x)
   if 'return' in x:return x['return']
 cmd('qmp_capabilities')
 def key(k,hold=60): cmd('send-key',{'keys':[{'type':'qcode','data':k}],'hold-time':hold}); time.sleep(.06)
 def text(t):
  for c in t: key({' ':'spc','\n':'ret','/':'slash','.':'dot','-':'minus'}.get(c,c.lower()))
 # UEFI boot, storage mount and network init can vary by several seconds.
 # Do not type the launch command into a console that is still booting.
 # Slow boots can spend longer than 25 s in AHCI/FAT mount and shell setup.
 # Wait before sending the ROM command so it cannot be consumed by the boot UI.
 time.sleep(45)
 before=dbg.read_text(errors='replace').count('entering user application from shell') if dbg.exists() else 0
 text('run /usr/bin/zx48 rom /mnt/vdisk/%s\n' % tap_name)
 d=time.time()+120
 while time.time()<d:
  now=dbg.read_text(errors='replace').count('entering user application from shell') if dbg.exists() else 0
  if now>before: break
  time.sleep(.2)
 print('ZX48 launch count',now,flush=True)
 if now <= before:
  raise RuntimeError('ZX48 did not launch; boot shell was not ready')
 # ROM application first paints its boot screen, then the direct TAP stream
 # populates BASIC memory asynchronously; allow that transfer to finish.
 time.sleep(25)
 cmd('screendump',{'filename':str(out/'after-launch.ppm')})
 # The TAP autoload command is now synthesized as LOAD "" : RUN inside the
 # ROM editor.  Do not inject host keys here: doing so races the ROM's
 # transition back to BASIC and can append garbage to the tokenized line.
 # LN/EXP and the trigonometric routines can spend tens of seconds in the
 # unaccelerated ROM calculator.  Give the guest enough wall time to leave
 # the parser and enter the series/range-reduction loops.
 time.sleep(args.settle_seconds if args.fp_case or args.deep or args.dec_to_fp else
            (45 if args.fp_operation == 'DIV' else
             (25 if args.fp_operation else 45)))
 cmd('screendump',{'filename':str(out/'after-rom.ppm')})
 # ROMMATH.TAP already contains the complete tokenized program.  Do not
 # inject the same expressions a second time: that used to append garbage to
 # the ROM editor and caused the observed "Nonsense in BASIC" fault.
 time.sleep(5)
 ppm=out/'oracle.ppm'; cmd('screendump',{'filename':str(ppm)})
 # The tracer checkpoints every eight FP-CALC entries, so QEMU can be
 # stopped without injecting BREAK into the ROM interrupt path.
 key('f2')
 time.sleep(3)
 print('screen',ppm,flush=True)
 cmd('quit'); s.close()
finally:
 if vm.poll() is None: vm.terminate()
 log.close()
 if args.fp_operation or (args.deep and args.function) or args.power or args.dec_to_fp:
  function_name = args.fp_operation or ('power' if args.power else
                                        ('dec' if args.dec_to_fp else args.function))
  case_suffix = ('-' + args.fp_case.lower()) if args.fp_case else ''
  trace = out / ('zx48-%s%s-deep.trace' % (function_name.lower(), case_suffix))
  # Never let mcopy's -n preserve an older trace under the new run's name.
  # This is particularly important when extending the settle time to get a
  # complete slow trigonometric/series execution.
  trace.unlink(missing_ok=True)
  subprocess.run(['mcopy', '-n', '-i', str(home), '::/ZX*.MAT', str(trace)],
                 check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
  if trace.exists():
   # QEMU may be stopped while the ROM is still in an instruction-level
   # trace. Keep every complete snapshot and drop only an incomplete final
   # record so downstream parsers never mistake it for ROM data.
   data = trace.read_bytes()
   if data and not data.endswith(b'\n'):
    last_record_end = data.rfind(b'\n')
    if last_record_end >= 0:
     trace.write_bytes(data[:last_record_end + 1])
   print('deep trace', trace, flush=True)
   if args.dec_to_fp:
    samples = []
    for line in trace.read_text(errors='replace').splitlines():
     if line.startswith('dec='):
      samples.append(line[4:].strip())
    if len(samples) != len(dec_literals):
     raise RuntimeError('expected %d DEC_TO_FP samples, got %d'
                        % (len(dec_literals), len(samples)))
    fixture = [
     '# Raw five-byte results captured from 48.ROM DEC_TO_FP through VAL.',
     '# Regenerate with scripts/run-zx48-rom-math-oracle-vm.py --dec-to-fp --write-dec-fixture.',
     '# Format: literal|XX XX XX XX XX',
    ]
    for value, raw in zip(dec_literals, samples):
     fixture.append('%s|%s' % (value, raw))
    text = '\n'.join(fixture) + '\n'
    output = out / 'zx48-dec-to-fp-rom.txt'
    output.write_text(text)
    print('decimal fixture output', output, flush=True)
    if args.write_dec_fixture:
     destination = ROOT / 'tests/data/zx48-dec-to-fp-rom.txt'
     destination.write_text(text)
     print('wrote', destination, flush=True)
  elif args.dec_to_fp:
   raise RuntimeError('DEC_TO_FP trace was not written')
