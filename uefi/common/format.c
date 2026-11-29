/*
 * format.c - tiny freestanding printf for the loader and the kernel.
 *
 * Supported: %s %c %d %i %u %x %X %p, the 'h'/'l'/'ll'/'z'/'t'/'j' length
 * modifiers, the '-'/'0'/'+'/' '/'#' flags and a decimal field width.
 * No floating point.
 *
 * The flags matter: iwlwifi prints its error-log dump with "%-28s" and
 * "0x%08X", so a formatter without '-' shows the verbatim "%-28s" instead of
 * the assert name -- which is exactly how the firmware's assert description
 * gets lost.
 *
 * Linux extensions that matter for the wireless stack:
 *   %pV  struct va_format indirection.  Every iwlwifi IWL_ERR/IWL_INFO/IWL_WARN
 *        reaches the console as dev_err(dev, "%pV", &vaf); without this the
 *        whole driver log degrades to "0x<&vaf>V".
 *   %pM/%pm  six-byte MAC address.
 */
#include "format.h"

struct outbuf {
    char *buf;
    unsigned long cap;
    unsigned long len;
};

/* ABI-compatible with include/linux/printk.h.  Kept local so this file stays
 * freestanding (the UEFI loader links it as well). */
struct va_format {
    const char *fmt;
    va_list *va;
};

static void fmt_core(struct outbuf *o, const char *fmt, va_list ap);

static void out_ch(struct outbuf *o, char c)
{
    if (o->cap != 0 && o->len < o->cap - 1)
        o->buf[o->len] = c;
    o->len++;
}

static void out_hex_byte(struct outbuf *o, unsigned char v)
{
    static const char digits[] = "0123456789abcdef";

    out_ch(o, digits[v >> 4]);
    out_ch(o, digits[v & 0xFu]);
}

static void out_uint(struct outbuf *o, unsigned long long value, unsigned base,
                     int upper, unsigned long width, int zero, int left,
                     int prefix)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[32];
    int n = 0;
    unsigned long used;

    if (value == 0)
        tmp[n++] = '0';
    while (value != 0) {
        tmp[n++] = digits[value % base];
        value /= base;
    }

    used = (unsigned long)n + (prefix ? 2u : 0u);
    if (prefix) {
        out_ch(o, '0');
        out_ch(o, upper ? 'X' : 'x');
    }
    if (!left) {
        while (used < width) {
            out_ch(o, zero ? '0' : ' ');
            used++;
        }
    }
    while (n > 0)
        out_ch(o, tmp[--n]);
    if (left) {
        while (used < width) {
            out_ch(o, ' ');
            used++;
        }
    }
}

static void fmt_core(struct outbuf *o, const char *fmt, va_list ap)
{
    while (*fmt != '\0') {
        unsigned long width = 0;
        int zero = 0;
        int left = 0;
        int lng = 0;
        char conv;

        if (*fmt != '%') {
            out_ch(o, *fmt++);
            continue;
        }
        fmt++;
        if (*fmt == '%') {
            out_ch(o, '%');
            fmt++;
            continue;
        }
        /* Linux's format strings rely on these flags, e.g. "%-28s" in
         * iwlwifi's error-log dump; without them the driver's diagnostics
         * print the format verbatim instead of the value. */
        for (;;) {
            if (*fmt == '-')
                left = 1;
            else if (*fmt == '0')
                zero = 1;
            else if (*fmt == '+' || *fmt == ' ' || *fmt == '#')
                ; /* accepted, ignored */
            else
                break;
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (unsigned long)(*fmt - '0');
            fmt++;
        }
        while (*fmt == 'l') {
            lng++;
            fmt++;
        }
        if (*fmt == 'z' || *fmt == 't' || *fmt == 'j') {
            lng = 2;            /* 64-bit on x86-64 */
            fmt++;
        } else if (*fmt == 'h') {
            fmt++;
            if (*fmt == 'h')
                fmt++;
            lng = 0;
        }
        conv = *fmt;
        if (conv == '\0')
            break;
        fmt++;

        switch (conv) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            unsigned long slen = 0;
            unsigned long pad;

            if (s == (const char *)0)
                s = "(null)";
            while (s[slen] != '\0')
                slen++;
            pad = (slen < width) ? width - slen : 0;
            if (!left)
                while (pad-- > 0)
                    out_ch(o, ' ');
            while (*s != '\0')
                out_ch(o, *s++);
            if (left)
                while (pad-- > 0)
                    out_ch(o, ' ');
            break;
        }
        case 'c':
            out_ch(o, (char)va_arg(ap, int));
            break;
        case 'd':
        case 'i': {
            long long sv;
            unsigned long long uv;
            int neg;

            if (lng >= 2)
                sv = va_arg(ap, long long);
            else if (lng == 1)
                sv = va_arg(ap, long);
            else
                sv = va_arg(ap, int);
            neg = sv < 0;
            uv = neg ? (unsigned long long)(-(sv + 1)) + 1ULL
                     : (unsigned long long)sv;
            if (neg)
                out_ch(o, '-');
            out_uint(o, uv, 10, 0, width, zero, left, 0);
            break;
        }
        case 'u':
        case 'x':
        case 'X': {
            unsigned long long uv;
            unsigned base = (conv == 'u') ? 10u : 16u;

            if (lng >= 2)
                uv = va_arg(ap, unsigned long long);
            else if (lng == 1)
                uv = va_arg(ap, unsigned long);
            else
                uv = va_arg(ap, unsigned int);
            out_uint(o, uv, base, conv == 'X', width, zero, left, 0);
            break;
        }
        case 'p': {
            if (*fmt == 'V') {
                struct va_format *vaf;
                va_list copy;

                fmt++;
                vaf = va_arg(ap, struct va_format *);
                if (vaf != (struct va_format *)0 &&
                    vaf->fmt != (const char *)0 &&
                    vaf->va != (va_list *)0) {
                    /* Same as lib/vsprintf.c: walk a copy so the caller's
                     * argument list stays usable after this message. */
                    va_copy(copy, *vaf->va);
                    fmt_core(o, vaf->fmt, copy);
                    va_end(copy);
                }
                break;
            }
            if (*fmt == 'M' || *fmt == 'm') {
                const unsigned char *m =
                    va_arg(ap, const unsigned char *);
                int sep = (*fmt == 'M');
                int i;

                fmt++;
                if (m == (const unsigned char *)0) {
                    const char *null = "(null)";
                    while (*null != '\0')
                        out_ch(o, *null++);
                    break;
                }
                for (i = 0; i < 6; i++) {
                    if (i != 0 && sep)
                        out_ch(o, ':');
                    out_hex_byte(o, m[i]);
                }
                break;
            }
            {
                unsigned long long pv =
                    (unsigned long long)(unsigned long)va_arg(ap, void *);

                /* %px / %pK / %pS ...: the extension letter is consumed and
                 * the plain pointer is printed. */
                if (*fmt != '\0')
                    fmt++;
                out_uint(o, pv, 16, 0, 16, 1, left, 1);
            }
            break;
        }
        default:
            out_ch(o, '%');
            out_ch(o, conv);
            break;
        }
    }
}

unsigned long mini_vsnprintf(char *out, unsigned long cap, const char *fmt, va_list ap)
{
    struct outbuf o;

    o.buf = out;
    o.cap = cap;
    o.len = 0;

    fmt_core(&o, fmt, ap);

    if (o.cap != 0) {
        unsigned long end = o.len < o.cap ? o.len : o.cap - 1;
        o.buf[end] = '\0';
    }
    return o.len;
}

unsigned long mini_snprintf(char *out, unsigned long cap, const char *fmt, ...)
{
    va_list ap;
    unsigned long ret;

    va_start(ap, fmt);
    ret = mini_vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    return ret;
}
