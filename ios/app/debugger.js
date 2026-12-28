// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What a debugger does for Mast on iOS, as a script of StikDebug's, which the app hands to it. At a breakpoint of ios/jit.c's, brk #0xf00d,
// x16 says what is wanted. 1: memory of x1 bytes that may run, whose address goes into x0. 0: the debugger goes, and the app runs on.
// All other signals are the app's own and go on to it.
function number(hex) {
  let v = 0n;
  for (let i = hex.length - 2; i >= 0; i -= 2) v = v << 8n | BigInt(parseInt(hex.substr(i, 2), 16));
  return v;
}
function bytes(v) {
  let s = '';
  for (let i = 0; i < 8; i++) { s += Number(v & 255n).toString(16).padStart(2, '0'); v >>= 8n; }
  return s;
}
// The reply to a stop has the registers by their numbers, which are hexadecimal.
function register(reply, name) {
  const found = new RegExp('[;]' + name + ':([0-9a-f]{16});').exec(reply);
  return found ? number(found[1]) : null;
}
log('Mast: attached ' + send_command('vAttach;' + get_pid().toString(16)));
let next = null;
for (let turn = 0; turn < 1000; turn++) {
  const reply = next || send_command('c');
  next = null;
  if (!reply || reply[0] == 'W' || reply[0] == 'X') break;
  const thread = /thread:([0-9a-f]+);/.exec(reply), pc = register(reply, '20');
  if (!thread || pc === null) continue;
  const id = thread[1], word = send_command('m' + pc.toString(16) + ',4');
  if (String(word).toLowerCase() != 'a0013ed4') {
    const signal = /^T([0-9a-f]{2})/.exec(reply);
    const after = signal ? send_command('vCont;C' + signal[1] + ':' + id + ';c') : null;
    if (after && /^[TSWX]/.test(after)) next = after;
    continue;
  }
  const what = register(reply, '10'), size = register(reply, '01');
  send_command('P20=' + bytes(pc + 4n) + ';thread:' + id + ';');
  if (what === 0n) break;
  if (what !== 1n || !size) continue;
  const at = send_command('_M' + size.toString(16) + ',rx');
  let place = 0n;
  if (at && /^[0-9a-fA-F]+$/.test(at)) {
    place = BigInt('0x' + at);
    log('Mast: ' + prepare_memory_region(place, size));
  }
  send_command('P0=' + bytes(place) + ';thread:' + id + ';');
}
log('Mast: ' + send_command('D'));
