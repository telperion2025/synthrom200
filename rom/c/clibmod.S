@ SPDX-License-Identifier: Apache-2.0
@ clibmod.S - the Shared C Library's module header, its tables of entries, and
@ what cannot be written in C: see clib.h.
        .syntax unified
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   clib_module

        .text
        .align  2
clib_module:
        .word   0
        .word   0
        .word   0
        .word   0
        .word   title - clib_module
        .word   help - clib_module
        .word   0
        .word   0x80680
        .word   swi_entry - clib_module
        .word   names - clib_module
        .word   0
title:  .asciz  "SharedCLibrary"
help:   .asciz  "Shared C Library\t3.75 (25 Dec 2026) synthrom200"
names:  .asciz  "SharedCLibrary"
        .asciz  "LibInitAPCS_A"
        .asciz  "LibInitAPCS_R"
        .asciz  "LibInitModule"
        .byte   0
        .align  2

@ r11 = 0-2: r0-r9 go to and come from the stack.
swi_entry:
        stmfd   sp!, {r0-r9, lr}
        mov     r0, r11
        mov     r1, sp
        bl      ck_connect
        cmp     r0, #0
        strne   r0, [sp]
        ldmfd   sp!, {r0-r9, lr}
        orrsne  pc, lr, #0x10000000
        bicseq  pc, lr, #0x10000000

@ Calls the C function c_name with an APCS frame and at least 1.4K of stack.
        .macro  frame size
        mov     ip, sp
        stmfd   sp!, {fp, ip, lr, pc}
        sub     fp, ip, #4
        sub     ip, sp, #\size
        cmp     ip, sl
        bllt    k_stkovf_split
        .endm
        .macro  deep name
cd_\name:
        frame   1408
        bl      c_\name
        ldmdb   fp, {fp, sp, pc}^
        .endm
@ The same for one with a double as its result: into the register f0.
        .macro  real name
cf_\name:
        frame   1408
        bl      c_\name
        stmfd   sp!, {r0, r1}
        .word   0xECBD8102              @ ldfd f0, [sp], #8
        ldmdb   fp, {fp, sp, pc}^
        .endm
@ The same with the arguments from number n on as a list.
        .macro  list name, function, n, first
cv_\name:
        stmfd   sp!, {r0-r3}
        mov     ip, sp
        stmfd   sp!, {fp, ip, lr, pc}
        sub     fp, ip, #4
        sub     ip, sp, #1408
        cmp     ip, sl
        bllt    k_stkovf_split
        .if     \first
        ldr     r0, [fp, #4]
        ldr     r1, [fp, #8]
        .else
        ldr     r1, [fp, #4]
        ldr     r0, [sl, #-540]
        ldr     r0, [r0]
        add     r0, r0, #\n
        .endif
        add     r2, fp, #\function
        .endm
        .macro  list_end name
        bl      c_\name
        ldmdb   fp, {fp, sp, lr}
        add     sp, sp, #16
        movs    pc, lr
        .endm
        list    printf, 8, 0x2C, 0
        list_end vfprintf
        list    fprintf, 12, 0, 1
        list_end vfprintf
        list    sprintf, 12, 0, 1
        list_end vsprintf
        list    scanf, 8, 4, 0
        list_end vfscanf
        list    fscanf, 12, 0, 1
        list_end vfscanf
        list    sscanf, 12, 0, 1
        list_end vsscanf

@ Places in struct kern, checked by clibkern.c.
        .set    ERROR, 400
        .set    REGS, 660

@ ---- the stack ----

@ A function needs more stack than there is; its frame is at fp.  It gets a new
@ chunk, and its return address becomes ck_return.  ip = the lowest address
@ it wants.  Keeps r0-r3.
        .global k_stkovf_split
k_stkovf_split_0frame:
k_stkovf_copy0args:
k_stkovf_copyargs:
        sub     ip, sp, #256
k_stkovf_split:
        tst     lr, #3                  @ SVC mode: there is only this one
        movsne  pc, lr
        stmfd   sp!, {r0-r3, lr}
        add     r0, sp, #20
        sub     r0, r0, ip
        bl      ck_more_stack
        ldr     r1, [fp, #-4]
        str     r1, [r0, #28]           @ back
        and     r1, r1, #0xFC000003
        ldr     r2, =ck_return
        orr     r1, r1, r2
        str     r1, [fp, #-4]
        ldr     r1, [r0, #12]
        add     sl, r0, #560
        mov     ip, sp
        add     sp, r0, r1
        ldmia   ip, {r0-r3, pc}^

@ Such a function ends: sp is right, and sl of its chunk.
ck_return:
        ldr     ip, [sl, #-532]         @ back
        stmfd   sp!, {r0, r1, r4, ip}
        sub     r0, sl, #560
        ldr     r1, [r0, #8]            @ the chunk before
        add     sl, r1, #560
        bl      ck_less_stack
        ldmfd   sp!, {r0, r1, r4, pc}^

@ r0 = init block, r1 = root chunk, r2 = its end, r4 = end of the memory
k_init:
        mov     r3, #0x70000            @ errors for invalid operations,
        .word   0xEE203110              @ wfs r3: division by 0, overflow
        add     sl, r1, #560
        mov     sp, r2
        mov     fp, #0
        mov     r3, r4
        bl      ck_start

@ In SVC mode, the return address is on the stack.  r0 = init block, r1 = base
@ of the stack
k_moduleinit:
        add     sl, r1, #560
        bl      ck_module_start
        ldmfd   sp!, {pc}^
@ In USR mode: r0 = init block, r6 = size of the stack in K << 16, r8 = the
@ private word of the module.
k_entermodule:
        mov     r4, r0
        mov     r6, r6, lsr #6
        cmp     r6, #4096
        movlo   r6, #4096
        mov     r5, #0x8000             @ root chunk
        add     sp, r5, r6
        mov     r0, r5
        mov     r1, r6
        ldr     r2, [r8]
        bl      ck_module_enter
        swi     0x20010                 @ OS_GetEnv
        mov     r3, r1
        mov     r0, r4
        mov     r4, r3
        mov     r1, r5
        add     r2, r5, r6
        mov     r3, #1
        b       k_init

        .global ck_jump
ck_jump:                                @ to the function r0 on the stack r1
        mov     sp, r1
        mov     fp, #0
        mov     lr, pc
        mov     pc, r0
        b       kn_exit
        .global ck_call
ck_call:                                @ r0 (r1, r2, r3)
        mov     ip, r0
        mov     r0, r1
        mov     r1, r2
        mov     r2, r3
        mov     pc, ip

@ int setjmp(jmp_buf), void longjmp(jmp_buf, int): r4-r9, sl, fp, sp, lr, and
@ f4-f7.
c_setjmp:
        stmia   r0!, {r4-r9, sl, fp, sp, lr}
        .word   0xED804200              @ sfm f4, 4, [r0]
        mov     r0, #0
        movs    pc, lr
c_longjmp:
        movs    r4, r1
        moveq   r4, #1
        mov     r5, r0
        ldr     r0, [r0, #24]           @ its sl
        bl      ck_unwind_to
        mov     r1, r4
        mov     ip, r5
        add     r0, r5, #40
        .word   0xED904200              @ lfm f4, 4, [r0]
        ldmia   ip, {r4-r9, sl, fp, sp, lr}
        mov     r0, r1
        movs    pc, lr

@ ---- numbers ----

k_udiv:                                 @ r1 / r0 -> r0, rest r1
        cmp     r0, #0
        beq     div_0
        mov     ip, r0
        mov     r0, r1
        mov     r1, ip
        stmfd   sp!, {lr}
        bl      __aeabi_uidivmod
        ldmfd   sp!, {pc}^
k_urem:
        stmfd   sp!, {lr}
        bl      k_udiv
        mov     r0, r1
        ldmfd   sp!, {pc}^
k_udiv10:
        mov     r1, r0
        mov     r0, #10
        b       k_udiv
k_sdiv:
        cmp     r0, #0
        beq     div_0
        mov     ip, r0
        mov     r0, r1
        mov     r1, ip
        stmfd   sp!, {lr}
        bl      __aeabi_idivmod
        ldmfd   sp!, {pc}^
k_srem:
        stmfd   sp!, {lr}
        bl      k_sdiv
        mov     r0, r1
        ldmfd   sp!, {pc}^
k_sdiv10:
        mov     r1, r0
        mov     r0, #10
        b       k_sdiv
c_divtest:
        cmp     r0, #0
        movsne  pc, lr
div_0:  ldr     r0, =ck_div0
        swi     0x2B                    @ OS_GenerateError
c_multiply:
        mul     r2, r1, r0
        mov     r0, r2
        movs    pc, lr

@ ---- calls to the system ----

        .global ck_swi
@ int ck_swi(u32 number, const u32 *in, u32 *out, int *carry): r0-r9 from in,
@ then to out.  -> 0 or the error.
ck_swi:
        stmfd   sp!, {r2-r9, fp, lr}
        ldr     r3, =0xE1A0F00B         @ mov pc, fp
        tst     r0, #0x80000000
        biceq   r2, r0, #0xFF000000
        orreq   r2, r2, #0x20000
        bicne   r2, r0, #0xFF000000
        orr     r2, r2, #0xEF000000
        stmfd   sp!, {r2, r3}
        mov     ip, r1
        adr     fp, 1f
        ldmia   ip, {r0-r9}
        mov     pc, sp
1:      ldr     ip, [sp, #8]
        stmia   ip, {r0-r9}
        mov     r1, #0
        movcs   r1, #1
        movvc   r0, #0
        ldr     ip, [sp, #12]
        cmp     ip, #0
        strne   r1, [ip]
        add     sp, sp, #16
        ldmfd   sp!, {r4-r9, fp, pc}

k_irqs_on:
        bics    pc, lr, #0x08000000
k_irqs_off:
        orrs    pc, lr, #0x08000000
k_irqs_disabled:
        mov     r0, pc
        ands    r0, r0, #0x08000000
        movs    pc, lr
c_nothing:
c_count1:
        movs    pc, lr
c_count:                                @ the word after the call
        bic     ip, lr, #0xFC000003
        ldr     r0, [ip]
        add     r0, r0, #1
        str     r0, [ip]
        adds    pc, lr, #4

@ ---- handlers of the environment: r12 or r0 = struct kern ----

        .global ck_error_entry, ck_exit_entry, ck_escape_entry, ck_callback_entry
@ An error, in USR mode; sp is where the program had it.
ck_error_entry:
        ldr     r3, [r0, #28]           @ root chunk
        bl      find_sl
        bl      ck_error
@ r3 = root chunk -> sl for the chunk with sp in it.  Uses r1-r3.
find_sl:
        add     sl, r3, #560            @ if there is none
1:      ldr     r1, [r3, #12]
        add     r1, r3, r1
        cmp     sp, r1
        cmpls   r3, sp
        addls   sl, r3, #560
        movls   pc, lr
        ldr     r3, [r3, #4]
        cmp     r3, #0
        bne     1b
        mov     pc, lr
ck_exit_entry:
        ldr     sl, [r12, #28]
        ldr     sp, [sl, #12]
        add     sp, sp, sl
        add     sl, sl, #560
        mov     fp, #0
        bl      kn_exit
@ Escape: r11 bit 6 set: pressed.  A callback follows.
ck_escape_entry:
        tst     r11, #64
        movseq  pc, lr
        mov     r11, #1
        str     r11, [r12, #44]
        mov     r12, #1
        movs    pc, lr
@ The callback, in SVC mode with IRQs off: the registers are in the buffer.
@ The program raises the signal itself: r0-r15 go onto its stack.
ck_callback_entry:
        add     r0, r12, #REGS & 0xFF   @ r12 = struct kern
        add     r0, r0, #REGS & 0xF00
        ldr     r2, [r0, #52]           @ sp
        sub     r2, r2, #68
        mov     r3, r2
        ldr     r1, [r12, #28]
        str     r1, [r3], #4            @ first the root chunk
        mov     r4, r0
        ldmia   r4!, {r5-r11, lr}
        stmia   r3!, {r5-r11, lr}
        ldmia   r4!, {r5-r11, lr}
        stmia   r3!, {r5-r11, lr}
        str     r2, [r0, #52]
        add     r1, r0, #52
        ldmia   r1, {r13, r14}^
        mov     r0, r0
        ldr     lr, =escape_go          @ go there in USR mode
        movs    pc, lr
escape_go:
        ldmfd   sp!, {r3}
        bl      find_sl
        bl      ck_escape
        ldmia   sp!, {r0-r12}
        add     sp, sp, #4
        ldmfd   sp!, {lr, pc}^

@ ---- a command as a child of the program ----

@ int ck_run(char *command, u32 used, struct kern *): moves the program to the
@ end of the memory while the command runs.  -> 0, or -2 after an error
        .global ck_run
ck_run:
        stmfd   sp!, {r4-r9, sl, fp, lr}
        mov     r4, r0
        mov     r5, r1
        mov     r6, r2
        swi     0x20010                 @ OS_GetEnv: r1 = end
        mov     r7, r1
        sub     r8, r5, #0x8000         @ size
        add     r8, r8, #31
        bic     r8, r8, #31
        sub     r9, r7, r8              @ where to
        sub     r9, r9, #32
        bic     r9, r9, #15
        cmp     r9, #0x10000            @ at least 32K for it
        mvnlo   r0, #1
        ldmfdlo sp!, {r4-r9, sl, fp, pc}
        add     r0, r9, r8              @ in the 32 bytes after it:
        stmia   r0, {r7, r8, sp}        @ end, size, sp
        str     r6, [r0, #12]           @ kern
        mov     r1, r8
        add     r2, r1, #0x8000
        mov     r3, r0
1:      ldmdb   r2!, {r5, r6, r7, ip}
        stmdb   r3!, {r5, r6, r7, ip}
        subs    r1, r1, #16
        bne     1b
        sub     r4, r4, #0x8000         @ the command has moved
        add     r4, r4, r9
        mov     r5, r0                  @ the block
        ldr     r0, =0xE51FF000         @ ldr pc, [pc]: handlers are in RAM
        mov     r1, r0
        ldr     r2, =child_exit
        ldr     r3, =child_error
        add     ip, r5, #16
        stmia   ip, {r0-r3}
        mov     sp, r9
        mov     r0, #0                  @ end of memory
        mov     r1, r9
        mov     r2, #0
        mov     r3, #0
        swi     0x20040
        mov     r0, #11                 @ exit handler
        add     r1, r5, #16
        mov     r2, r5
        swi     0x20040
        mov     r0, #6                  @ error handler
        add     r1, r5, #20
        mov     r2, r5
        ldr     r3, [r5, #12]
        sub     r3, r3, #0x8000
        add     r3, r3, r9
        add     r3, r3, #ERROR
        mov     r0, #6
        swi     0x20040
        mov     r0, r4
        mov     r12, r5
        swi     0x20005                 @ OS_CLI
        mov     r0, #0
        mvnvs   r0, #1
        b       child_end
child_error:
        mov     r12, r0
        mvn     r0, #1
        b       child_end
child_exit:
        mov     r0, #0
child_end:                              @ r12 = the block
        mov     r11, r0
        ldmia   r12, {r7, r8, sp}
        sub     r2, r12, r8
        mov     r3, #0x8000
1:      ldmia   r2!, {r4, r5, r6, r9}
        stmia   r3!, {r4, r5, r6, r9}
        subs    r8, r8, #16
        bne     1b
        mov     r0, #0
        mov     r1, r7
        mov     r2, #0
        mov     r3, #0
        swi     0x20040
        mov     r0, r11
        ldmfd   sp!, {r4-r9, sl, fp, pc}
        .ltorg

@ ---- C functions with more stack ----
        deep    __assert
        deep    __filbuf
        deep    __flsbuf
        deep    _backtrace
        deep    asctime
        deep    calloc
        deep    ctime
        deep    fclose
        deep    fflush
        deep    fgetc
        deep    fgets
        deep    fopen
        deep    fputc
        deep    fputs
        deep    fread
        deep    free
        deep    freopen
        deep    fseek
        deep    fsetpos
        deep    ftell
        deep    fwrite
        deep    getchar
        deep    getenv
        deep    gets
        deep    malloc
        deep    mktime
        deep    perror
        deep    putchar
        deep    puts
        deep    qsort
        deep    realloc
        deep    remove
        deep    rename
        deep    rewind
        deep    setbuf
        deep    setvbuf
        deep    strftime
        deep    system
        deep    tmpfile
        deep    tmpnam
        deep    vfprintf
        deep    vprintf_
        deep    vsprintf
        real    acos
        real    asin
        real    atan
        real    cos
        real    sin
        real    tan
        real    cosh
        real    sinh
        real    tanh
        real    exp
        real    frexp
        real    ldexp
        real    log
        real    log10
        real    modf
        real    sqrt
        real    ceil
        real    fabs
        real    floor
        real    atof
        real    strtod
        real    _ldfp
        real    difftime
        real    atan2
        real    pow
        real    fmod

@ ---- the entries, in the order of the manual ----
        .global ck_entries, cl_entries
ck_entries:
        .word   k_init, k_exit, k_setreturncode, k_exittraphandler
        .word   k_unwind, k_procname, k_language, k_command_string
        .word   k_hostos, k_swi, k_osbyte, k_osrdch
        .word   k_oswrch, k_osbget, k_osbput, k_osgbpb
        .word   k_osword, k_osfind, k_osfile, k_osargs
        .word   k_oscli, k_last_oserror, k_system, k_getenv
        .word   k_setenv, k_register_allocs, k_alloc, k_stkovf_split_0frame
        .word   k_stkovf_split, k_stkovf_copyargs, k_stkovf_copy0args, k_udiv
        .word   k_urem, k_udiv10, k_sdiv, k_srem
        .word   k_sdiv10, k_fpavailable, k_moduleinit, k_irqs_on
        .word   k_irqs_off, k_irqs_disabled, k_entermodule, k_escape_seen
        .word   k_current_stack_chunk, k_swi_c, k_register_slotextend, k_raise_error
cl_entries:
        .word   c_trap, c_trap, c_event, c_event
        .word   k_stkovf_split_0frame, k_stkovf_split, k_udiv, k_urem
        .word   k_sdiv, c_divtest, k_srem, c_multiply
        .word   c__rd1chk, c__rd2chk, c__rd4chk, c__wr1chk
        .word   c__wr2chk, c__wr4chk, c_main, c_exit
        .word   c__clib_initialise, cd__backtrace, c_count, c_count1
        .word   c__stfp, cf__ldfp, cv_printf, cv_fprintf
        .word   cv_sprintf, c_clock, cf_difftime, cd_mktime
        .word   c_time, cd_asctime, cd_ctime, c_gmtime
        .word   c_localtime, cd_strftime, c_memcpy, c_memmove
        .word   c_strcpy, c_strncpy, c_strcat, c_strncat
        .word   c_memcmp, c_strcmp, c_strncmp, c_memchr
        .word   c_strchr, c_strcspn, c_strpbrk, c_strrchr
        .word   c_strspn, c_strstr, c_strtok, c_memset
        .word   c_strerror, c_strlen, cf_atof, c_atoi
        .word   c_atoi, cf_strtod, c_strtol, c_strtoul
        .word   c_rand, c_srand, cd_calloc, cd_free
        .word   cd_malloc, cd_realloc, c_abort, c_atexit
        .word   c_exit, cd_getenv, cd_system, c_bsearch
        .word   cd_qsort, c_abs, c_div, c_abs
        .word   c_div, cd_remove, cd_rename, cd_tmpfile
        .word   cd_tmpnam, cd_fclose, cd_fflush, cd_fopen
        .word   cd_freopen, cd_setbuf, cd_setvbuf, cv_printf
        .word   cv_fprintf, cv_sprintf, cv_scanf, cv_fscanf
        .word   cv_sscanf, cd_vprintf_, cd_vfprintf, cd_vsprintf
        .word   cd_vprintf_, cd_fgetc, cd_fgets, cd_fputc
        .word   cd_fputs, cd___filbuf, cd_fgetc, cd_getchar
        .word   cd_gets, cd___flsbuf, cd_fputc, cd_putchar
        .word   cd_puts, c_ungetc, cd_fread, cd_fwrite
        .word   c_fgetpos, cd_fseek, cd_fsetpos, cd_ftell
        .word   cd_rewind, c_clearerr, c_feof, c_ferror
        .word   cd_perror, c_nothing, c_nothing, c_nothing
        .word   c_signal, c_raise, c_setjmp, c_longjmp
        .word   cf_acos, cf_asin, cf_atan, cf_atan2
        .word   cf_cos, cf_sin, cf_tan, cf_cosh
        .word   cf_sinh, cf_tanh, cf_exp, cf_frexp
        .word   cf_ldexp, cf_log, cf_log10, cf_modf
        .word   cf_pow, cf_sqrt, cf_ceil, cf_fabs
        .word   cf_floor, cf_fmod, c_setlocale, c_isalnum
        .word   c_isalpha, c_iscntrl, c_isdigit, c_isgraph
        .word   c_islower, c_isprint, c_ispunct, c_isspace
        .word   c_isupper, c_isxdigit, c_tolower, c_toupper
        .word   cd___assert, c_memcpy, c_memset_words, c_localeconv
        .word   c_mblen, c_mbtowc, c_wctomb, c_mbstowcs
        .word   c_wcstombs, c_strxfrm, c_strcmp, c__clib_finalisemodule
        .word   c__clib_version, c_finalise, cd_tmpnam
