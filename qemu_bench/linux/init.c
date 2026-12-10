/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * /init for the Linux boot benchmarks: run the programs named on the kernel
 * command line, report through a page of memory that loadlinux prints, and
 * power off.
 *
 *   bench.run=<program>[:<arg>][,<program>[:<arg>]...]
 *
 * Without bench.run the system powers off as soon as user space is up.
 */

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define CONSOLE_MAGIC 0x4e4f4342u /* "BCON" */

struct console {
    uint32_t magic;
    uint32_t len;
    char text[];
};

static struct console *con;

static void con_write(const char *s, size_t n)
{
    size_t room = BENCH_CONSOLE_SIZE - sizeof(*con) - con->len;

    if (n > room) {
        n = room;
    }
    memcpy(con->text + con->len, s, n);
    con->len += n;
}

static void con_puts(const char *s)
{
    con_write(s, strlen(s));
}

/* Run /bin/<spec>, where spec is name[:arg]; copy its output to the console. */
static int run(char *spec)
{
    char *arg = strchr(spec, ':');
    char path[128], buf[512];
    int fd[2], status;
    ssize_t n;

    if (arg) {
        *arg++ = '\0';
    }
    snprintf(path, sizeof(path), "/bin/%s", spec);
    if (pipe(fd)) {
        return 0;
    }

    pid_t pid = fork();
    if (pid == 0) {
        dup2(fd[1], 1);
        dup2(fd[1], 2);
        close(fd[0]);
        close(fd[1]);
        execl(path, spec, arg, (char *)NULL);
        perror(path);
        _exit(127);
    }
    close(fd[1]);
    while ((n = read(fd[0], buf, sizeof(buf))) > 0) {
        con_write(buf, n);
    }
    close(fd[0]);
    return pid > 0 && waitpid(pid, &status, 0) == pid &&
           WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int main(void)
{
    static char cmdline[1024];
    int ok = 1, fd;

    mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
    mount("proc", "/proc", "proc", 0, NULL);

    /* There is no console, so fds 0-2 may be closed. */
    do {
        fd = open("/dev/null", O_RDWR);
    } while (fd >= 0 && fd < 3);

    fd = open("/dev/mem", O_RDWR | O_SYNC);
    con = mmap(NULL, BENCH_CONSOLE_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED,
               fd, BENCH_CONSOLE_ADDR);
    if (con == MAP_FAILED) {
        reboot(RB_POWER_OFF);
    }
    con->len = 0;
    con->magic = CONSOLE_MAGIC;
    con_puts("bench-init: up\n");

    fd = open("/proc/cmdline", O_RDONLY);
    if (read(fd, cmdline, sizeof(cmdline) - 1) < 0) {
        ok = 0;
    }
    close(fd);

    char *list = strstr(cmdline, "bench.run=");
    if (list) {
        list += strlen("bench.run=");
        list[strcspn(list, " \n")] = '\0';
        for (char *spec = strtok(list, ","); spec; spec = strtok(NULL, ",")) {
            ok &= run(spec);
        }
    }

    con_puts(ok ? "PASS bench-init\n" : "FAIL bench-init\n");
    __sync_synchronize();
    reboot(RB_POWER_OFF);
    return 1;
}
