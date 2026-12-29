/* SPDX-License-Identifier: Apache-2.0
 * basic2.h - what only basic.c and expr.c share.
 */
#ifndef BASIC2_H
#define BASIC2_H
#define NHASH 64
extern var  *names[NHASH];
extern char *freed[64];
extern u8   *ttop;
extern u32   seed[2], time0;
extern int   erl, err;

void check_escape(void);
void call_proc(int kind, val *v);
int  os_var(int n);
int  mode_now(void);
int  number(const u8 **s, val *v);
void number_of(const char *p, int len, val *v);
int  tokenise_expression(const char *s, u8 *to);
void *var_data(var *v);
void free_text(strvar *s);
void operate(val *a, int op, const val *b);
void array_get(const array *a, int et, int i, val *v);
int  array_name(lval *l);
int  any_variable(lval *l);
void factor_only(val *v);
u32  library_list(void);
int  call(u32 address, int with);               /* call.c */

/* start.S */
struct param;
int  call_code(u32 address, int *regs, struct param *list, int n);
void set_handlers(void);
void leave_basic(void) __attribute__((noreturn));
void leave_with(const u32 *error) __attribute__((noreturn));
void on_stack(u8 *sp, void (*f)(int), int arg) __attribute__((noreturn));
#endif
