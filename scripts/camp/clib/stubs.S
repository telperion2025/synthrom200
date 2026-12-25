@ SPDX-License-Identifier: Apache-2.0
@ stubs.S - the tables of the Shared C Library in a program or module: it puts
@ branches to its functions there.  The programs are made with gcc, which knows
@ neither the registers of doubles nor floating point instructions: names that
@ start with v_ need the functions at the end.
        .syntax unified
        .arch   armv2
        .arm
        .text
        .global stubs, kernel_data, c_data
stubs:  .word   1, kernel_vectors, kernel_vectors_end, kernel_data, kernel_data + 0x31C
        .word   2, c_vectors, c_vectors_end, c_data, c_data + 0xB48
        .word   -1

        .macro  entry name
        .global \name
\name:  .word   0
        .endm
kernel_vectors:
        entry   _kernel_init
        entry   _kernel_exit
        entry   _kernel_setreturncode
        entry   _kernel_exittraphandler
        entry   _kernel_unwind
        entry   _kernel_procname
        entry   _kernel_language
        entry   _kernel_command_string
        entry   _kernel_hostos
        entry   _kernel_swi
        entry   _kernel_osbyte
        entry   _kernel_osrdch
        entry   _kernel_oswrch
        entry   _kernel_osbget
        entry   _kernel_osbput
        entry   _kernel_osgbpb
        entry   _kernel_osword
        entry   _kernel_osfind
        entry   _kernel_osfile
        entry   _kernel_osargs
        entry   _kernel_oscli
        entry   _kernel_last_oserror
        entry   _kernel_system
        entry   _kernel_getenv
        entry   _kernel_setenv
        entry   _kernel_register_allocs
        entry   _kernel_alloc
        entry   _kernel_stkovf_split_0frame
        entry   _kernel_stkovf_split
        entry   _kernel_stkovf_copyargs
        entry   _kernel_stkovf_copy0args
        entry   _kernel_udiv
        entry   _kernel_urem
        entry   _kernel_udiv10
        entry   _kernel_sdiv
        entry   _kernel_srem
        entry   _kernel_sdiv10
        entry   _kernel_fpavailable
        entry   _kernel_moduleinit
        entry   _kernel_irqs_on
        entry   _kernel_irqs_off
        entry   _kernel_irqs_disabled
        entry   _kernel_entermodule
        entry   _kernel_escape_seen
        entry   _kernel_current_stack_chunk
        entry   _kernel_swi_c
        entry   _kernel_register_slotextend
        entry   _kernel_raise_error
kernel_vectors_end:
c_vectors:
        entry   trapHandler
        entry   uncaughtTrapHandler
        entry   eventHandler
        entry   unhandledEventHandler
        entry   x_stack_overflow
        entry   x_stack_overflow_1
        entry   x_udivide
        entry   x_uremainder
        entry   x_divide
        entry   x_divtest
        entry   x_remainder
        entry   x_multiply
        entry   _rd1chk
        entry   _rd2chk
        entry   _rd4chk
        entry   _wr1chk
        entry   _wr2chk
        entry   _wr4chk
        entry   _main
        entry   _exit
        entry   _clib_initialise
        entry   _backtrace
        entry   _count
        entry   _count1
        entry   v__stfp
        entry   v__ldfp
        entry   _printf
        entry   _fprintf
        entry   _sprintf
        entry   clock
        entry   v_difftime
        entry   mktime
        entry   time
        entry   asctime
        entry   ctime
        entry   gmtime
        entry   localtime
        entry   strftime
        entry   memcpy
        entry   memmove
        entry   strcpy
        entry   strncpy
        entry   strcat
        entry   strncat
        entry   memcmp
        entry   strcmp
        entry   strncmp
        entry   memchr
        entry   strchr
        entry   strcspn
        entry   strpbrk
        entry   strrchr
        entry   strspn
        entry   strstr
        entry   strtok
        entry   memset
        entry   strerror
        entry   strlen
        entry   v_atof
        entry   atoi
        entry   atol
        entry   v_strtod
        entry   strtol
        entry   strtoul
        entry   rand
        entry   srand
        entry   calloc
        entry   free
        entry   malloc
        entry   realloc
        entry   abort
        entry   atexit
        entry   exit
        entry   getenv
        entry   system
        entry   bsearch
        entry   qsort
        entry   abs
        entry   div
        entry   labs
        entry   ldiv
        entry   remove
        entry   rename
        entry   tmpfile
        entry   _old_tmpnam
        entry   fclose
        entry   fflush
        entry   fopen
        entry   freopen
        entry   setbuf
        entry   setvbuf
        entry   printf
        entry   fprintf
        entry   sprintf
        entry   scanf
        entry   fscanf
        entry   sscanf
        entry   vprintf
        entry   vfprintf
        entry   vsprintf
        entry   _vprintf
        entry   fgetc
        entry   fgets
        entry   fputc
        entry   fputs
        entry   __filbuf
        entry   getc
        entry   getchar
        entry   gets
        entry   __flsbuf
        entry   putc
        entry   putchar
        entry   puts
        entry   ungetc
        entry   fread
        entry   fwrite
        entry   fgetpos
        entry   fseek
        entry   fsetpos
        entry   ftell
        entry   rewind
        entry   clearerr
        entry   feof
        entry   ferror
        entry   perror
        entry   __ignore_signal_handler
        entry   __error_signal_marker
        entry   __default_signal_handler
        entry   signal
        entry   raise
        entry   setjmp
        entry   longjmp
        entry   v_acos
        entry   v_asin
        entry   v_atan
        entry   v_atan2
        entry   v_cos
        entry   v_sin
        entry   v_tan
        entry   v_cosh
        entry   v_sinh
        entry   v_tanh
        entry   v_exp
        entry   v_frexp
        entry   v_ldexp
        entry   v_log
        entry   v_log10
        entry   v_modf
        entry   v_pow
        entry   v_sqrt
        entry   v_ceil
        entry   v_fabs
        entry   v_floor
        entry   v_fmod
        entry   setlocale
        entry   isalnum
        entry   isalpha
        entry   iscntrl
        entry   isdigit
        entry   isgraph
        entry   islower
        entry   isprint
        entry   ispunct
        entry   isspace
        entry   isupper
        entry   isxdigit
        entry   tolower
        entry   toupper
        entry   __assert
        entry   _memcpy
        entry   _memset
        entry   localeconv
        entry   mblen
        entry   mbtowc
        entry   wctomb
        entry   mbstowcs
        entry   wcstombs
        entry   strxfrm
        entry   strcoll
        entry   _clib_finalisemodule
        entry   _clib_version
        entry   finalise
        entry   tmpnam
c_vectors_end:
        .ltorg

@ ---- doubles ----

@ A function with the double in r0 and r1, for a second one in r2 and r3 too
        .macro  one name
        .global \name
\name:  stmfd   sp!, {lr}
        mov     ip, r0
        mov     r0, r1
        mov     r1, ip
        bl      v_\name
        b       result
        .endm
        .macro  two name
        .global \name
\name:  stmfd   sp!, {lr}
        mov     ip, r0
        mov     r0, r1
        mov     r1, ip
        mov     ip, r2
        mov     r2, r3
        mov     r3, ip
        bl      v_\name
        b       result
        .endm
        .macro  gives name
        .global \name
\name:  stmfd   sp!, {lr}
        bl      v_\name
        b       result
        .endm
result: .word   0xED2D8102              @ stfd f0, [sp, #-8]!
        ldmfd   sp!, {r0, r1}
        mov     ip, r0
        mov     r0, r1
        mov     r1, ip
        ldmfd   sp!, {pc}
        one     acos
        one     asin
        one     atan
        one     cos
        one     sin
        one     tan
        one     cosh
        one     sinh
        one     tanh
        one     exp
        one     log
        one     log10
        one     sqrt
        one     ceil
        one     fabs
        one     floor
        one     frexp
        one     ldexp
        one     modf
        two     atan2
        two     pow
        two     fmod
        gives   atof
        gives   strtod
        gives   difftime
        gives   _ldfp

        .global _stfp
_stfp:  mov     ip, r0
        mov     r0, r1
        mov     r1, ip
        b       v__stfp

@ ---- what gcc calls for arithmetic ----

        .macro  math name, instruction
        .global \name
\name:  stmfd   sp!, {lr}
        stmfd   sp!, {r0}
        stmfd   sp!, {r1}
        .word   0xECBD8102              @ ldfd f0, [sp], #8
        stmfd   sp!, {r2}
        stmfd   sp!, {r3}
        .word   0xECBD9102              @ ldfd f1, [sp], #8
        .word   \instruction            @ ...d f0, f0, f1
        b       result
        .endm
        math    __aeabi_dadd, 0xEE000181
        math    __aeabi_dmul, 0xEE100181
        math    __aeabi_dsub, 0xEE200181
        math    __aeabi_ddiv, 0xEE400181
        .macro  compare name, yes
        .global \name
\name:  stmfd   sp!, {lr}               @ in SVC mode the instructions change it
        stmfd   sp!, {r0}
        stmfd   sp!, {r1}
        .word   0xECBD8102
        stmfd   sp!, {r2}
        stmfd   sp!, {r3}
        .word   0xECBD9102
        .word   0xEE90F111              @ cmf f0, f1
        mov     r0, #0
        mov\yes  r0, #1
        ldmfd   sp!, {pc}
        .endm
        compare __aeabi_dcmpeq, eq
        compare __aeabi_dcmplt, mi
        compare __aeabi_dcmple, ls
        compare __aeabi_dcmpgt, gt
        compare __aeabi_dcmpge, ge
        .global __aeabi_i2d, __aeabi_d2iz, __aeabi_f2d, __aeabi_d2f
__aeabi_i2d:
        stmfd   sp!, {lr}
        .word   0xEE000190              @ fltd f0, r0
        b       result
__aeabi_d2iz:
        stmfd   sp!, {lr}
        stmfd   sp!, {r0}
        stmfd   sp!, {r1}
        .word   0xECBD8102
        .word   0xEE100170              @ fixz r0, f0
        ldmfd   sp!, {pc}
__aeabi_f2d:
        stmfd   sp!, {r0, lr}
        .word   0xECBD0101              @ ldfs f0, [sp], #4
        b       result
__aeabi_d2f:
        stmfd   sp!, {lr}
        stmfd   sp!, {r0}
        stmfd   sp!, {r1}
        .word   0xECBD8102
        .word   0xED2D0101              @ stfs f0, [sp, #-4]!
        ldmfd   sp!, {r0, pc}

@ ---- and for division ----

        .global __aeabi_idiv, __aeabi_idivmod, __aeabi_uidiv, __aeabi_uidivmod
__aeabi_idiv:
__aeabi_idivmod:
        mov     ip, r0
        mov     r0, r1
        mov     r1, ip
        b       x_divide
__aeabi_uidiv:
__aeabi_uidivmod:
        mov     ip, r0
        mov     r0, r1
        mov     r1, ip
        b       x_udivide

@ int deep(int n): calls itself n times, with 256 bytes each time and a check
@ of the stack as in compiled code.  -> n + ... + 1
        .global deep
deep:
        mov     ip, sp
        stmfd   sp!, {r4, fp, ip, lr, pc}
        sub     fp, ip, #4
        cmp     sp, sl
        bllt    x_stack_overflow
        sub     sp, sp, #240
        str     sp, [sp, #236]
        mov     r4, r0
        subs    r0, r0, #1
        movle   r0, #0
        blgt    deep
        add     r0, r0, r4
        ldmdb   fp, {r4, fp, sp, pc}^
@ int large(int n): the same once with 8000 bytes
        .global large
large:
        mov     ip, sp
        stmfd   sp!, {r4, fp, ip, lr, pc}
        sub     fp, ip, #4
        sub     ip, sp, #8000
        cmp     ip, sl
        bllt    x_stack_overflow_1
        sub     sp, sp, #8000
        str     r0, [sp]
        ldr     r0, [sp]
        ldmdb   fp, {r4, fp, sp, pc}^
        .ltorg
        .data
kernel_data:
        .space  0x31C
c_data: .space  0xB48
        .global errno, stdin, stdout, stderr
        .set    errno, c_data
        .set    stdin, c_data + 4
        .set    stdout, c_data + 0x2C
        .set    stderr, c_data + 0x54
