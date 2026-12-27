/* Copyright 2026 The Krypton Authors
 * Use of this source code is governed by the GPL-3.0 license in LICENSE.
 *
 * One entry per libwayland-client function, each jumping to the system
 * library's function with every argument left where the caller put it. That
 * also covers the variadic ones, which C can't forward. The first call through
 * an entry in a process that hasn't connected yet loads the library.
 */

#if defined(__x86_64__)

  .text

/* Saves what may hold an argument, loads the library, and retries. %r11 holds
 * the slot. %al counts vector registers in a variadic call; no Wayland function
 * takes a floating-point argument, so the vector registers aren't saved. */
  .p2align 4
  .type krypton_wayland_client_resolve, @function
krypton_wayland_client_resolve:
  .cfi_startproc
  pushq %rbp
  .cfi_adjust_cfa_offset 8
  .cfi_rel_offset %rbp, 0
  movq %rsp, %rbp
  .cfi_def_cfa_register %rbp
  pushq %rdi
  pushq %rsi
  pushq %rdx
  pushq %rcx
  pushq %r8
  pushq %r9
  pushq %rax
  pushq %r11
  call krypton_wayland_client_require
  popq %r11
  popq %rax
  popq %r9
  popq %r8
  popq %rcx
  popq %rdx
  popq %rsi
  popq %rdi
  popq %rbp
  .cfi_def_cfa %rsp, 8
  leaq krypton_wayland_client_functions(%rip), %r10
  jmpq *(%r10, %r11, 8)
  .cfi_endproc
  .size krypton_wayland_client_resolve, . - krypton_wayland_client_resolve

.macro THUNK slot, name
  .globl \name
  .hidden \name
  .p2align 4
  .type \name, @function
\name:
  .cfi_startproc
  endbr64
  movl $\slot, %r11d
  movq krypton_wayland_client_functions + 8 * \slot (%rip), %r10
  testq %r10, %r10
  jz krypton_wayland_client_resolve
  jmpq *%r10
  .cfi_endproc
  .size \name, . - \name
.endm

#elif defined(__aarch64__)

  .text

/* Saves what may hold an argument, loads the library, and retries. x17 holds
 * the slot. No Wayland function takes a floating-point argument, so the vector
 * registers aren't saved. */
  .p2align 4
  .type krypton_wayland_client_resolve, %function
krypton_wayland_client_resolve:
  .cfi_startproc
  stp x29, x30, [sp, #-96]!
  .cfi_def_cfa_offset 96
  .cfi_offset x29, -96
  .cfi_offset x30, -88
  mov x29, sp
  stp x0, x1, [sp, #16]
  stp x2, x3, [sp, #32]
  stp x4, x5, [sp, #48]
  stp x6, x7, [sp, #64]
  stp x8, x17, [sp, #80]
  bl krypton_wayland_client_require
  ldp x0, x1, [sp, #16]
  ldp x2, x3, [sp, #32]
  ldp x4, x5, [sp, #48]
  ldp x6, x7, [sp, #64]
  ldp x8, x17, [sp, #80]
  ldp x29, x30, [sp], #96
  .cfi_def_cfa_offset 0
  .cfi_restore x29
  .cfi_restore x30
  adrp x16, krypton_wayland_client_functions
  add x16, x16, :lo12:krypton_wayland_client_functions
  ldr x16, [x16, x17, lsl #3]
  br x16
  .cfi_endproc
  .size krypton_wayland_client_resolve, . - krypton_wayland_client_resolve

.macro THUNK slot, name
  .globl \name
  .hidden \name
  .p2align 4
  .type \name, %function
\name:
  .cfi_startproc
  hint #34 /* bti c */
  mov w17, #\slot
  adrp x16, krypton_wayland_client_functions
  add x16, x16, :lo12:krypton_wayland_client_functions
  ldr x16, [x16, x17, lsl #3]
  cbz x16, krypton_wayland_client_resolve
  br x16
  .cfi_endproc
  .size \name, . - \name
.endm

#else
#error "The Wayland client thunks support x64 and arm64 only."
#endif

#define KRYPTON_WL_FUNCTION(slot, name) THUNK slot, name
#define KRYPTON_WL_CONNECT_FUNCTION(slot, name) THUNK slot, krypton_real_##name
#include "third_party/krypton_wayland_client/client_functions.inc"

/* The stack never needs to be executable. */
  .section .note.GNU-stack, "", %progbits
