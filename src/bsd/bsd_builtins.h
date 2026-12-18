/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_BSD_BUILTINS_H
#define NTZSH_BSD_BUILTINS_H

#include <stdbool.h>
#include <stddef.h>

typedef struct Shell Shell;

bool bsd_append_shell_arg(char *dest, size_t dest_size, size_t *length,
                          const char *arg, bool separate);

/* Text & Stream */
int cmd_grep(Shell *self, int argc, char **argv);
int cmd_sed(Shell *self, int argc, char **argv);
int cmd_awk(Shell *self, int argc, char **argv);
int cmd_cat(Shell *self, int argc, char **argv);
int cmd_cut(Shell *self, int argc, char **argv);
int cmd_tr(Shell *self, int argc, char **argv);
int cmd_sort(Shell *self, int argc, char **argv);
int cmd_uniq(Shell *self, int argc, char **argv);
int cmd_wc(Shell *self, int argc, char **argv);
int cmd_head(Shell *self, int argc, char **argv);
int cmd_tail(Shell *self, int argc, char **argv);
int cmd_tee(Shell *self, int argc, char **argv);
int cmd_comm(Shell *self, int argc, char **argv);
int cmd_column(Shell *self, int argc, char **argv);
int cmd_paste(Shell *self, int argc, char **argv);
int cmd_fold(Shell *self, int argc, char **argv);
int cmd_expand(Shell *self, int argc, char **argv);
int cmd_unexpand(Shell *self, int argc, char **argv);
int cmd_dos2unix(Shell *self, int argc, char **argv);
int cmd_unix2dos(Shell *self, int argc, char **argv);

/* File & Filesystem */
int cmd_find(Shell *self, int argc, char **argv);
int cmd_xargs(Shell *self, int argc, char **argv);
int cmd_basename(Shell *self, int argc, char **argv);
int cmd_dirname(Shell *self, int argc, char **argv);
int cmd_touch(Shell *self, int argc, char **argv);
int cmd_stat(Shell *self, int argc, char **argv);
int cmd_file(Shell *self, int argc, char **argv);
int cmd_ls(Shell *self, int argc, char **argv);
int cmd_ln(Shell *self, int argc, char **argv);
int cmd_readlink(Shell *self, int argc, char **argv);
int cmd_du(Shell *self, int argc, char **argv);
int cmd_df(Shell *self, int argc, char **argv);
int cmd_chmod(Shell *self, int argc, char **argv);
int cmd_chown(Shell *self, int argc, char **argv);
int cmd_chgrp(Shell *self, int argc, char **argv);
int cmd_sync(Shell *self, int argc, char **argv);

/* Hashes */
int cmd_md5(Shell *self, int argc, char **argv);
int cmd_sha1(Shell *self, int argc, char **argv);
int cmd_sha256(Shell *self, int argc, char **argv);
int cmd_cksum(Shell *self, int argc, char **argv);

/* System & Process */
int cmd_uname(Shell *self, int argc, char **argv);
int cmd_id(Shell *self, int argc, char **argv);
int cmd_whoami(Shell *self, int argc, char **argv);
int cmd_doas(Shell *self, int argc, char **argv);
int doas_run_worker(const char *pipe_prefix);
int doas_ipc_self_test(void);
int cmd_uptime(Shell *self, int argc, char **argv);
int cmd_env(Shell *self, int argc, char **argv);
int cmd_printenv(Shell *self, int argc, char **argv);
int cmd_sleep(Shell *self, int argc, char **argv);
int cmd_yes(Shell *self, int argc, char **argv);
int cmd_true(Shell *self, int argc, char **argv);
int cmd_false(Shell *self, int argc, char **argv);
int cmd_seq(Shell *self, int argc, char **argv);
int cmd_printf(Shell *self, int argc, char **argv);
int cmd_cal(Shell *self, int argc, char **argv);
int cmd_free(Shell *self, int argc, char **argv);

/* Binary, Encoding & Chunks */
int cmd_hexdump(Shell *self, int argc, char **argv);
int cmd_hd(Shell *self, int argc, char **argv);
int cmd_strings(Shell *self, int argc, char **argv);
int cmd_base64(Shell *self, int argc, char **argv);
int cmd_b64encode(Shell *self, int argc, char **argv);
int cmd_b64decode(Shell *self, int argc, char **argv);
int cmd_split(Shell *self, int argc, char **argv);
int cmd_cmp(Shell *self, int argc, char **argv);

/* Process Management & Timing */
int cmd_ps(Shell *self, int argc, char **argv);
int cmd_top(Shell *self, int argc, char **argv);
int cmd_kill(Shell *self, int argc, char **argv);
int cmd_killall(Shell *self, int argc, char **argv);
int cmd_pkill(Shell *self, int argc, char **argv);
int cmd_pgrep(Shell *self, int argc, char **argv);
int cmd_time(Shell *self, int argc, char **argv);
int cmd_timeout(Shell *self, int argc, char **argv);

/* Scripting & Utilities */
int cmd_mktemp(Shell *self, int argc, char **argv);
int cmd_realpath(Shell *self, int argc, char **argv);
int cmd_which(Shell *self, int argc, char **argv);
int cmd_whereis(Shell *self, int argc, char **argv);
int cmd_uuidgen(Shell *self, int argc, char **argv);
int cmd_mkfifo(Shell *self, int argc, char **argv);
int cmd_nl(Shell *self, int argc, char **argv);
int cmd_join(Shell *self, int argc, char **argv);
int cmd_rev(Shell *self, int argc, char **argv);
int cmd_fmt(Shell *self, int argc, char **argv);
int cmd_look(Shell *self, int argc, char **argv);
int cmd_jot(Shell *self, int argc, char **argv);

/* Network Primitives */
int cmd_nc(Shell *self, int argc, char **argv);
int cmd_fetch(Shell *self, int argc, char **argv);

/* Additional Stream & System */
int cmd_tsort(Shell *self, int argc, char **argv);
int cmd_colrm(Shell *self, int argc, char **argv);
int cmd_lam(Shell *self, int argc, char **argv);
int cmd_lockf(Shell *self, int argc, char **argv);
int cmd_banner(Shell *self, int argc, char **argv);

/* Clipboard / Pasteboard (BSD Darwin) */
int cmd_pbcopy(Shell *self, int argc, char **argv);
int cmd_pbpaste(Shell *self, int argc, char **argv);

/* Additional BSD Utilities */
int cmd_ifconfig(Shell *self, int argc, char **argv);
int cmd_vis(Shell *self, int argc, char **argv);
int cmd_unvis(Shell *self, int argc, char **argv);
int cmd_apply(Shell *self, int argc, char **argv);
int cmd_rs(Shell *self, int argc, char **argv);
int cmd_sum(Shell *self, int argc, char **argv);
int cmd_shuf(Shell *self, int argc, char **argv);
int cmd_script(Shell *self, int argc, char **argv);
int cmd_ncal(Shell *self, int argc, char **argv);
int cmd_units(Shell *self, int argc, char **argv);
int cmd_pagesize(Shell *self, int argc, char **argv);

/* Additional Advanced BSD Coreutils */
int cmd_more(Shell *self, int argc, char **argv);
int cmd_caesar(Shell *self, int argc, char **argv);
int cmd_whois(Shell *self, int argc, char **argv);
int cmd_host(Shell *self, int argc, char **argv);
int cmd_csplit(Shell *self, int argc, char **argv);
int cmd_shar(Shell *self, int argc, char **argv);
int cmd_diff3(Shell *self, int argc, char **argv);
int cmd_sysctl(Shell *self, int argc, char **argv);
int cmd_vmstat(Shell *self, int argc, char **argv);

/* Additional 14 BSD Utilities */
int cmd_netstat(Shell *self, int argc, char **argv);
int cmd_ping(Shell *self, int argc, char **argv);
int cmd_traceroute(Shell *self, int argc, char **argv);
int cmd_arp(Shell *self, int argc, char **argv);
int cmd_od(Shell *self, int argc, char **argv);
int cmd_pr(Shell *self, int argc, char **argv);
int cmd_col(Shell *self, int argc, char **argv);
int cmd_colcrt(Shell *self, int argc, char **argv);
int cmd_factor(Shell *self, int argc, char **argv);
int cmd_primes(Shell *self, int argc, char **argv);
int cmd_dc(Shell *self, int argc, char **argv);
int cmd_sponge(Shell *self, int argc, char **argv);
int cmd_ts(Shell *self, int argc, char **argv);
int cmd_calendar(Shell *self, int argc, char **argv);
int cmd_morse(Shell *self, int argc, char **argv);

/* Additional BSD Utilities (Batch 3) */
int cmd_sockstat(Shell *self, int argc, char **argv);
int cmd_dig(Shell *self, int argc, char **argv);
int cmd_curl(Shell *self, int argc, char **argv);
int cmd_fuser(Shell *self, int argc, char **argv);
int cmd_devinfo(Shell *self, int argc, char **argv);
int cmd_sha512(Shell *self, int argc, char **argv);
int cmd_sha384(Shell *self, int argc, char **argv);
int cmd_signify(Shell *self, int argc, char **argv);
int cmd_leave(Shell *self, int argc, char **argv);
int cmd_rot13(Shell *self, int argc, char **argv);
int cmd_deroff(Shell *self, int argc, char **argv);
int cmd_lookbib(Shell *self, int argc, char **argv);
int cmd_chop(Shell *self, int argc, char **argv);

/* Advanced BSD, Windows & Archive Utilities (Batch 4) */
int cmd_diff(Shell *self, int argc, char **argv);
int cmd_patch(Shell *self, int argc, char **argv);
int cmd_truncate(Shell *self, int argc, char **argv);
int cmd_tree(Shell *self, int argc, char **argv);
int cmd_watch(Shell *self, int argc, char **argv);
int cmd_chflags(Shell *self, int argc, char **argv);
int cmd_nice(Shell *self, int argc, char **argv);
int cmd_renice(Shell *self, int argc, char **argv);
int cmd_xxd(Shell *self, int argc, char **argv);
int cmd_shred(Shell *self, int argc, char **argv);
int cmd_robocopy(Shell *self, int argc, char **argv);
int cmd_xcopy(Shell *self, int argc, char **argv);
int cmd_rsync(Shell *self, int argc, char **argv);
int cmd_tar(Shell *self, int argc, char **argv);
int cmd_zip(Shell *self, int argc, char **argv);
int cmd_unzip(Shell *self, int argc, char **argv);
int cmd_gzip(Shell *self, int argc, char **argv);
int cmd_gunzip(Shell *self, int argc, char **argv);
int cmd_zcat(Shell *self, int argc, char **argv);
int cmd_jq(Shell *self, int argc, char **argv);
int cmd_cp(Shell *self, int argc, char **argv);
int cmd_mv(Shell *self, int argc, char **argv);
int cmd_rm(Shell *self, int argc, char **argv);
int cmd_date(Shell *self, int argc, char **argv);
int cmd_tty(Shell *self, int argc, char **argv);
int cmd_logname(Shell *self, int argc, char **argv);
int cmd_pathchk(Shell *self, int argc, char **argv);
int cmd_getconf(Shell *self, int argc, char **argv);
int cmd_expr(Shell *self, int argc, char **argv);
int cmd_dd(Shell *self, int argc, char **argv);

/* POSIX & Zsh Test Primitives */
int cmd_test(Shell *self, int argc, char **argv);
int cmd_bracket(Shell *self, int argc, char **argv);
int cmd_double_bracket(Shell *self, int argc, char **argv);

/* Dynamic Module Loader */
int cmd_zmodload(Shell *self, int argc, char **argv);

bool is_bsd_builtin_name(const char *name);
const char **get_bsd_builtin_names(void);
int dispatch_bsd_builtin(Shell *self, int argc, char **argv);

#endif /* NTZSH_BSD_BUILTINS_H */
