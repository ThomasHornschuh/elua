/* Kilo -- A very simple editor in less than 1-kilo lines of code (as counted
 *         by "cloc"). Does not depend on libcurses, directly emits VT100
 *         escapes on the terminal.
 *
 * -----------------------------------------------------------------------
 *
 * Copyright (C) 2016 Salvatore Sanfilippo <antirez at gmail dot com>
 *
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *  *  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 *
 *  *  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "platform_conf.h"
#ifdef BUILD_EDITOR

#define KILO_VERSION "0.1.0 eLua"

#define _BSD_SOURCE
#define _GNU_SOURCE

#include <term.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <sys/types.h>
#include <ioctl.h>
#include <unistd.h>
#include <stdarg.h>
#include <fcntl.h>
#include <stdbool.h>

#include "common.h"

/* Syntax highlight types */
#define HL_NORMAL 0
#define HL_NONPRINT 1
#define HL_COMMENT 2   /* Single line comment. */
#define HL_MLCOMMENT 3 /* Multi-line comment. */
#define HL_KEYWORD1 4
#define HL_KEYWORD2 5
#define HL_STRING 6
#define HL_NUMBER 7
#define HL_MATCH 8      /* Search match. */

#define HL_HIGHLIGHT_STRINGS (1<<0)
#define HL_HIGHLIGHT_NUMBERS (1<<1)

struct editorSyntax {
    int syntaxId;
    char **filematch;
    char **keywords;
    char singleline_comment_start[2];
    char multiline_comment_start[3];
    char multiline_comment_end[6];
    int flags;
};

/* This structure represents a single line of the file we are editing. */
typedef struct erow {
    int idx;            /* Row index in the file, zero-based. */
    int size;           /* Size of the row, excluding the null term. */
    int rsize;          /* Size of the rendered row. */
    char *chars;        /* Row content. */
    char *render;       /* Row content "rendered" for screen (for TABs). */
    unsigned char *hl;  /* Syntax highlight type for each character in render.*/
    int hl_oc;          /* Row had open comment at end in last syntax highlight
                           check. */
} erow;


struct editorConfig {
    int cx,cy;  /* Cursor x and y position in characters */
    int rowoff;     /* Offset of row displayed. */
    int coloff;     /* Offset of column displayed. */
    int screenrows; /* Number of rows that we can show */
    int screencols; /* Number of cols that we can show */
    int numrows;    /* Number of rows */
    int rawmode;    /* Is terminal raw mode enabled? */
    erow *row;      /* Rows */
    int dirty;      /* File modified but not saved. */
    char *filename; /* Currently open filename */
    char statusmsg[80];
    char display_filename[21];
    time_t statusmsg_time;
    struct editorSyntax *syntax;    /* Current syntax highlight, or NULL. */
    int cursor_upate_only; /* <>0 indicates that only cursor position update is needed */
};

static struct editorConfig E;

struct winsize {
    unsigned short ws_row;
    unsigned short ws_col;
};


#define TAB 9 // Tab Control char

enum KEY_ACTION{
        KEY_NULL = 0,       /* NULL */
        CTRL_C = KC_CTRL_C,         /* Ctrl-c */
        CTRL_D = KC_CTRL_D,         /* Ctrl-d */
        CTRL_F = KC_CTRL_F,         /* Ctrl-f */
        CTRL_H = KC_BACKSPACE,         /* Ctrl-h */

        TAB_KEY = KC_TAB,
        CTRL_L = KC_CTRL_L,        /* Ctrl+l */
        ENTER = KC_ENTER,         /* Enter */
        CTRL_Q = KC_CTRL_Q,        /* Ctrl-q */
        CTRL_S = KC_CTRL_S,        /* Ctrl-s */
        CTRL_U = KC_CTRL_U,        /* Ctrl-u */
        ESC = KC_ESC,           /* Escape */
        BACKSPACE =  127,   /* Backspace */
        /* The following are just soft codes, not really reported by the
         * terminal directly. */
        ARROW_LEFT = KC_LEFT,
        ARROW_RIGHT = KC_RIGHT,
        ARROW_UP = KC_UP,
        ARROW_DOWN = KC_DOWN,
        DEL_KEY =KC_DEL,
        HOME_KEY = KC_HOME,
        END_KEY = KC_END,
        PAGE_UP =KC_PAGEUP,
        PAGE_DOWN = KC_PAGEDOWN
};

static void editorSetStatusMessage(const char *fmt, ...);

static int global_quit = 0; // Signal that user has quit the editor

/* =========================== Syntax highlights DB =========================
 *
 * In order to add a new syntax, define two arrays with a list of file name
 * matches and keywords. The file name matches are used in order to match
 * a given syntax with a given file name: if a match pattern starts with a
 * dot, it is matched as the last past of the filename, for example ".c".
 * Otherwise the pattern is just searched inside the filenme, like "Makefile").
 *
 * The list of keywords to highlight is just a list of words, however if they
 * a trailing '|' character is added at the end, they are highlighted in
 * a different color, so that you can have two different sets of keywords.
 *
 * Finally add a stanza in the HLDB global variable with two two arrays
 * of strings, and a set of flags in order to enable highlighting of
 * comments and numbers.
 *
 * The characters for single and multi line comments must be exactly two
 * and must be provided as well (see the C language example).
 *
 * There is no support to highlight patterns currently. */

/* C / C++ */
static char *C_HL_extensions[] = {".c",".cpp",NULL};
static char *C_HL_keywords[] = {
        /* A few C / C++ keywords */
        "switch","if","while","for","break","continue","return","else",
        "struct","union","typedef","static","enum","class",
        /* C types */
        "int|","long|","double|","float|","char|","unsigned|","signed|",
        "void|",NULL
};

static char *Lua_HL_extensions[] = {".lua",NULL};
static char *Lua_HL_keywords[] = {
        /* Lua reserved words */
        "and","break","do","else","elseif","end",
        "false","for","function","if","in","local",
        "nil","not","or","repeat","return","then",
        "true","until","while",
        /* Lua standard libs */
        "string|","table|","math|","coroutine|","io|","debug|","os|",
        // eLua libs
        "uart|","term|","tmr|","cpu|","adc|","bit|","elua|","i2c|",
        "pack|","rpc|","net|","pd|","pio|","pwm|","spi|","bonfire|",
        // global names
        "print|","require|","_G|","loadstring|","loadfile|",
        NULL
};


#define ID_C 1
#define ID_LUA 2

/* Here we define an array of syntax highlights by extensions, keywords,
 * comments delimiters and flags. */
static struct editorSyntax HLDB[] = {
    {
        /* C / C++ */
        ID_C,
        C_HL_extensions,
        C_HL_keywords,
        "//","/*","*/",
        HL_HIGHLIGHT_STRINGS | HL_HIGHLIGHT_NUMBERS
    },
    {
       // Lua
        ID_LUA,
        Lua_HL_extensions,
        Lua_HL_keywords,
        "--","[[","--]]",
        HL_HIGHLIGHT_STRINGS | HL_HIGHLIGHT_NUMBERS
    }

};


static time_t __time(time_t *dummy)
{
   return cmn_systimer_get() / 1000000L;
}


#define HLDB_ENTRIES (sizeof(HLDB)/sizeof(HLDB[0]))

/* ======================= Low level terminal handling ====================== */



/* Read a key from the terminal put in raw mode, trying to handle
 * escape sequences. */
static int editorReadKey(int fd) {

    return term_getch(TERM_INPUT_WAIT);
    // int nread;
    // char c, seq[3];
    // while ((nread = read(fd,&c,1)) == 0);
    // if (nread == -1) exit(1);
    //
    // while(1) {
    //     switch(c) {
    //     case ESC:    /* escape sequence */
    //         /* If this is just an ESC, we'll timeout here. */
    //         if (read(fd,seq,1) == 0) return ESC;
    //         if (read(fd,seq+1,1) == 0) return ESC;
    //
    //         /* ESC [ sequences. */
    //         if (seq[0] == '[') {
    //             if (seq[1] >= '0' && seq[1] <= '9') {
    //                 /* Extended escape, read additional byte. */
    //                 if (read(fd,seq+2,1) == 0) return ESC;
    //                 if (seq[2] == '~') {
    //                     switch(seq[1]) {
    //                     case '3': return DEL_KEY;
    //                     case '5': return PAGE_UP;
    //                     case '6': return PAGE_DOWN;
    //                     }
    //                 }
    //             } else {
    //                 switch(seq[1]) {
    //                 case 'A': return ARROW_UP;
    //                 case 'B': return ARROW_DOWN;
    //                 case 'C': return ARROW_RIGHT;
    //                 case 'D': return ARROW_LEFT;
    //                 case 'H': return HOME_KEY;
    //                 case 'F': return END_KEY;
    //                 }
    //             }
    //         }
    //
    //         /* ESC O sequences. */
    //         else if (seq[0] == 'O') {
    //             switch(seq[1]) {
    //             case 'H': return HOME_KEY;
    //             case 'F': return END_KEY;
    //             }
    //         }
    //         break;
    //     default:
    //         return c;
    //     }
    // }
}

/* Use the ESC [6n escape sequence to query the horizontal cursor position
 * and return it. On error -1 is returned, on success the position of the
 * cursor is stored at *rows and *cols and 0 is returned. */
static int getCursorPosition(int ifd, int ofd, int *rows, int *cols) {
    char buf[32];
    unsigned int i = 0;


    /* Report cursor location */
    term_putstr("\x1b[6n", 4);

    /* Read the response: ESC [ rows ; cols R */
    while (i < sizeof(buf)-1) {
        buf[i]=term_rawgetch(TERM_INPUT_WAIT);
        if (buf[i] == 'R') break;
        i++;
    }
    buf[i] = '\0';

    /* Parse it. */
    if (buf[0] != '\x1b' || buf[1] != '[') return -1;
    if (sscanf(buf+2,"%d;%d",rows,cols) != 2) return -1;
    return 0;
}

/* Try to get the number of columns in the current terminal. If the ioctl()
 * call fails the function will try to query the terminal itself.
 * Returns 0 on success, -1 on error. */
static int getWindowSize(int ifd, int ofd, int *rows, int *cols) {

    int orig_row, orig_col, retval;

    /* Get the initial position so we can restore it later. */
    retval = getCursorPosition(ifd, ofd, &orig_row, &orig_col);
    if (retval == -1)
        goto failed;

    /* Go to right/bottom margin and get position. */
    term_putstr("\x1b[999C\x1b[999B", 12);

    retval = getCursorPosition(ifd, ofd, rows, cols);
    if (retval == -1)
        goto failed;

    /* Restore position. */
    char seq[32];
    snprintf(seq, 32, "\x1b[%d;%dH", orig_row, orig_col);
    term_putstr(seq, strlen(seq));

    return 0;

failed:
    return -1;
}

/* ====================== Syntax highlight color scheme  ==================== */

static int is_separator(int c) {
    return c == '\0' || isspace(c) || strchr(",.()+-/*=~%[];",c) != NULL;
}

/* Return true if the specified row last char is part of a multi line comment
 * that starts at this row or at one before, and does not end at the end
 * of the row but spawns to the next row. */
int editorRowHasOpenComment(erow *row) {
    if (row->hl && row->rsize && row->hl[row->rsize-1] == HL_MLCOMMENT &&
        (row->rsize < 2 || (row->render[row->rsize-2] != '*' ||
                            row->render[row->rsize-1] != '/'))) return 1;
    return 0;
}

/* Set every byte of row->hl (that corresponds to every character in the line)
 * to the right syntax highlight type (HL_* defines). */
static void editorUpdateSyntax(erow *row) {
    row->hl = realloc(row->hl,row->rsize);
    memset(row->hl,HL_NORMAL,row->rsize);

    if (E.syntax == NULL) return; /* No syntax, everything is HL_NORMAL. */

    int i, prev_sep, in_string, in_comment;
    char *p;
    char **keywords = E.syntax->keywords;
    char *scs = E.syntax->singleline_comment_start;
    char *mcs = E.syntax->multiline_comment_start;
    char *mce = E.syntax->multiline_comment_end;
    int  syntaxId = E.syntax->syntaxId;
    int rem_size = row->rsize; // Remaining line length

    /* Point to the first non-space char. */
    p = row->render;
    i = 0; /* Current char offset */
    while(*p && isspace(*p)) {
        p++;
        i++;
        rem_size--;
    }
    prev_sep = 1; /* Tell the parser if 'i' points to start of word. */
    in_string = 0; /* Are we inside "" or '' ? */
    in_comment = 0; /* Are we inside multi-line comment? */

    /* If the previous line has an open comment, this line starts
     * with an open comment state. */
    if (row->idx > 0 ) // && editorRowHasOpenComment(&E.row[row->idx-1]))
        in_comment = E.row[row->idx-1].hl_oc;
     else
       in_comment = 0;



    while(*p) {

        /* Handle single line comments. */
        if (prev_sep &&  !in_comment &&  rem_size >= 2 && *p == scs[0] && *(p+1) == scs[1]) {

            if (syntaxId==ID_LUA && rem_size>=4 && *(p+2)==mcs[0] && *(p+3)==mcs[1]) {
               // Special handling for Lua multiline comments --[[ ]]--
               in_comment = 1;
               memset(row->hl+i,HL_COMMENT,4);
               p += 4; i += 4; rem_size -= 4;

               continue;
            } else {
              /* From here to end is a comment */
              memset(row->hl+i,HL_COMMENT,row->size-i);
              break;
            }
        }

        /* Handle multi line comments. */
        if (in_comment) {
            row->hl[i] = HL_MLCOMMENT;
            int slen=strlen(mce); // Lenght of end delimiter

            if ( rem_size >= slen &&  strncmp(p,mce,slen)==0  ) {
                memset(row->hl+i+1,HL_MLCOMMENT,slen-1);
                p += slen; i += slen; rem_size -= slen;

                in_comment = 0;
                prev_sep = 1;
                continue;
            } else {
                prev_sep = 0;
                p++; i++; rem_size--;
                continue;
            }
        } else if ( rem_size >= 2 && syntaxId != ID_LUA &&  *p == mcs[0] && *(p+1) == mcs[1]) {
            row->hl[i] = HL_MLCOMMENT;
            row->hl[i+1] = HL_MLCOMMENT;
            p += 2; i += 2; rem_size -= 2;
            in_comment = 1;
            prev_sep = 0;
            continue;
        }

        /* Handle "" and '' */
        if (in_string) {
            row->hl[i] = HL_STRING;
            if (*p == '\\') {
                row->hl[i+1] = HL_STRING;
                p += 2; i += 2; rem_size -= 2;
                prev_sep = 0;
                continue;
            }
            if (*p == in_string) in_string = 0;
            p++; i++;
            continue;
        } else {
            if (*p == '"' || *p == '\'') {
                in_string = *p;
                row->hl[i] = HL_STRING;
                p++; i++; rem_size--;
                prev_sep = 0;
                continue;
            }
        }

        /* Handle non printable chars. */
        if (!isprint(*p)) {
            row->hl[i] = HL_NONPRINT;
            p++; i++; rem_size--;
            prev_sep = 0;
            continue;
        }

        /* Handle numbers */
        if ((isdigit(*p) && (prev_sep || row->hl[i-1] == HL_NUMBER)) ||
            (*p == '.' && i >0 && row->hl[i-1] == HL_NUMBER)) {
            row->hl[i] = HL_NUMBER;
            p++; i++; rem_size--;
            prev_sep = 0;
            continue;
        }

        /* Handle keywords and lib calls */
        if (prev_sep) {
            int j;
            for (j = 0; keywords[j]; j++) {
                int klen = strlen(keywords[j]);
                int kw2 = keywords[j][klen-1] == '|';
                if (kw2) klen--;

                if (!memcmp(p,keywords[j],klen) &&
                    is_separator(*(p+klen)))
                {
                    /* Keyword */
                    memset(row->hl+i,kw2 ? HL_KEYWORD2 : HL_KEYWORD1,klen);
                    p += klen;
                    i += klen;
                    rem_size -= klen;
                    break;
                }
            }
            if (keywords[j] != NULL) {
                prev_sep = 0;
                continue; /* We had a keyword match */
            }
        }

        /* Not special chars */
        prev_sep = is_separator(*p);
        p++; i++; rem_size--;
    }

    /* Propagate syntax change to the next row if the open comment
     * state changed. This may recursively affect all the following rows
     * in the file. */
    //int oc = editorRowHasOpenComment(row);
    int old_oc = row->hl_oc;
    row->hl_oc = in_comment;
    if (old_oc  != in_comment && row->idx+1 < E.numrows)
        editorUpdateSyntax(&E.row[row->idx+1]);

}

/* Maps syntax highlight token types to terminal colors. */
static int editorSyntaxToColor(int hl) {
    switch(hl) {
    case HL_COMMENT:
    case HL_MLCOMMENT: return 36;     /* cyan */
    case HL_KEYWORD1: return 33;    /* yellow */
    case HL_KEYWORD2: return 32;    /* green */
    case HL_STRING: return 35;      /* magenta */
    case HL_NUMBER: return 31;      /* red */
    case HL_MATCH: return 34;      /* blue */
    default: return 37;             /* white */
    }
}

/* Select the syntax highlight scheme depending on the filename,
 * setting it in the global state E.syntax. */
static void editorSelectSyntaxHighlight(char *filename) {
    for (unsigned int j = 0; j < HLDB_ENTRIES; j++) {
        struct editorSyntax *s = HLDB+j;
        unsigned int i = 0;
        while(s->filematch[i]) {
            char *p;
            int patlen = strlen(s->filematch[i]);
            if ((p = strstr(filename,s->filematch[i])) != NULL) {
                if (s->filematch[i][0] != '.' || p[patlen] == '\0') {
                    E.syntax = s;
                    return;
                }
            }
            i++;
        }
    }
}

/* ======================= Editor rows implementation ======================= */

/* Update the rendered version and the syntax highlight of a row. */
static void editorUpdateRow(erow *row) {
    int tabs = 0, nonprint = 0, j, idx;

   /* Create a version of the row we can directly print on the screen,
     * respecting tabs, substituting non printable characters with '?'. */
    free(row->render);
    for (j = 0; j < row->size; j++)
        if (row->chars[j] == TAB) tabs++;

    row->render = malloc(row->size + tabs*8 + nonprint*9 + 1);
    idx = 0;
    for (j = 0; j < row->size; j++) {
        if (row->chars[j] == TAB) {
            row->render[idx++] = ' ';
            while((idx+1) % 8 != 0) row->render[idx++] = ' ';
        } else {
            row->render[idx++] = row->chars[j];
        }
    }
    row->rsize = idx;
    row->render[idx] = '\0';

    /* Update the syntax highlighting attributes of the row. */
    editorUpdateSyntax(row);
}

/* Insert a row at the specified position, shifting the other rows on the bottom
 * if required. */
static void editorInsertRow(int at, char *s, size_t len) {
    if (at > E.numrows) return;
    E.row = realloc(E.row,sizeof(erow)*(E.numrows+1));
    if (at != E.numrows) {
        memmove(E.row+at+1,E.row+at,sizeof(E.row[0])*(E.numrows-at));
        for (int j = at+1; j <= E.numrows; j++) E.row[j].idx=j;
    }
    E.row[at].size = len;
    E.row[at].chars = malloc(len+1);
    if (len) memcpy(E.row[at].chars,s,len);
    E.row[at].chars[len] = '\0';
    E.row[at].hl = NULL;
    E.row[at].hl_oc = 0;
    E.row[at].render = NULL;
    E.row[at].rsize = 0;
    E.row[at].idx = at;
    editorUpdateRow(E.row+at);
    E.numrows++;
    E.dirty++;
}

/* Free row's heap allocated stuff. */
static void editorFreeRow(erow *row) {
    free(row->render);
    free(row->chars);
    free(row->hl);
}

/* Remove the row at the specified position, shifting the remainign on the
 * top. */
static void editorDelRow(int at) {
    erow *row;

    if (at >= E.numrows) return;
    row = E.row+at;
    editorFreeRow(row);
    memmove(E.row+at,E.row+at+1,sizeof(E.row[0])*(E.numrows-at-1));
    for (int j = at; j < E.numrows-1; j++) E.row[j].idx=j;
    E.row[E.numrows-1].idx=-1; // only for debug purposes: mark invalid lines
    E.numrows--;
    E.dirty++;
}

// TH
static void editorDelCurrentRow()
{
int row=E.rowoff+E.cy;

  editorDelRow(row);
  if( row < E.numrows) editorUpdateSyntax(&E.row[row]);
}

/* Turn the editor rows into a single heap-allocated string.
 * Returns the pointer to the heap-allocated string and populate the
 * integer pointed by 'buflen' with the size of the string, escluding
 * the final nulterm. */
static char *editorRowsToString(int *buflen) {
    char *buf = NULL, *p;
    int totlen = 0;
    int j;

    /* Compute count of bytes */
    for (j = 0; j < E.numrows; j++)
        totlen += E.row[j].size+1; /* +1 is for "\n" at end of every row */
    *buflen = totlen;
    totlen++; /* Also make space for nulterm */

    p = buf = malloc(totlen);
    if (!buf) return NULL;
    for (j = 0; j < E.numrows; j++) {
        memcpy(p,E.row[j].chars,E.row[j].size);
        p += E.row[j].size;
        *p = '\n';
        p++;
    }
    *p = '\0';
    return buf;
}

/* Insert a character at the specified position in a row, moving the remaining
 * chars on the right if needed. */
static void editorRowInsertChar(erow *row, int at, int c) {
    if (at > row->size) {
        /* Pad the string with spaces if the insert location is outside the
         * current length by more than a single character. */
        int padlen = at-row->size;
        /* In the next line +2 means: new char and null term. */
        row->chars = realloc(row->chars,row->size+padlen+2);
        memset(row->chars+row->size,' ',padlen);
        row->chars[row->size+padlen+1] = '\0';
        row->size += padlen+1;
    } else {
        /* If we are in the middle of the string just make space for 1 new
         * char plus the (already existing) null term. */
        row->chars = realloc(row->chars,row->size+2);
        memmove(row->chars+at+1,row->chars+at,row->size-at+1);
        row->size++;
    }
    row->chars[at] = c;
    editorUpdateRow(row);
    E.dirty++;
}

/* Append the string 's' at the end of a row */
static void editorRowAppendString(erow *row, char *s, size_t len) {
    row->chars = realloc(row->chars,row->size+len+1);
    memcpy(row->chars+row->size,s,len);
    row->size += len;
    row->chars[row->size] = '\0';
    editorUpdateRow(row);
    E.dirty++;
}

/* Delete the character at offset 'at' from the specified row. */
static void editorRowDelChar(erow *row, int at) {
    if (row->size <= at) return;
    memmove(row->chars+at,row->chars+at+1,row->size-at);
    editorUpdateRow(row);
    row->size--;
    E.dirty++;
}

/* Insert the specified char at the current prompt position. */
static void editorInsertChar(int c) {
    int filerow = E.rowoff+E.cy;
    int filecol = E.coloff+E.cx;
    erow *row = (filerow >= E.numrows) ? NULL : &E.row[filerow];

    /* If the row where the cursor is currently located does not exist in our
     * logical representaion of the file, add enough empty rows as needed. */
    if (!row) {
        while(E.numrows <= filerow)
            editorInsertRow(E.numrows,"",0);
    }
    row = &E.row[filerow];
    editorRowInsertChar(row,filecol,c);
    if (E.cx == E.screencols-1)
        E.coloff++;
    else
        E.cx++;
    E.dirty++;
}

/* Inserting a newline is slightly complex as we have to handle inserting a
 * newline in the middle of a line, splitting the line as needed. */
static void editorInsertNewline(void) {
    int filerow = E.rowoff+E.cy;
    int filecol = E.coloff+E.cx;
    erow *row = (filerow >= E.numrows) ? NULL : &E.row[filerow];

    if (!row) {
        if (filerow == E.numrows) {
            editorInsertRow(filerow,"",0);
            goto fixcursor;
        }
        return;
    }
    /* If the cursor is over the current line size, we want to conceptually
     * think it's just over the last character. */
    if (filecol >= row->size) filecol = row->size;
    if (filecol == 0) {
        editorInsertRow(filerow,"",0);
    } else {
        /* We are in the middle of a line. Split it between two rows. */
        editorInsertRow(filerow+1,row->chars+filecol,row->size-filecol);
        row = &E.row[filerow];
        row->chars[filecol] = '\0';
        row->size = filecol;
        editorUpdateRow(row);
    }
fixcursor:
    if (E.cy == E.screenrows-1) {
        E.rowoff++;
    } else {
        E.cy++;
    }
    E.cx = 0;
    E.coloff = 0;
}

/* Delete the char at the current prompt position. */
static void editorDelChar(bool bkspc) {
    int filerow = E.rowoff+E.cy;
    int filecol = E.coloff+E.cx+(!bkspc?1:0);
    erow *row = (filerow >= E.numrows) ? NULL : &E.row[filerow];

    if (!row || (filecol == 0 && filerow == 0)) return;
    if (filecol == 0) {
        /* Handle the case of column 0, we need to move the current line
         * on the right of the previous one. */
        filecol = E.row[filerow-1].size;
        editorRowAppendString(&E.row[filerow-1],row->chars,row->size);
        editorDelRow(filerow);
        row = NULL;
        if (E.cy == 0)
            E.rowoff--;
        else
            E.cy--;
        E.cx = filecol;
        if (E.cx >= E.screencols) {
            int shift = (E.screencols-E.cx)+1;
            E.cx -= shift;
            E.coloff += shift;
        }
    } else {
        editorRowDelChar(row,filecol-1);
        if (bkspc) {
          if (E.cx == 0 && E.coloff)
             E.coloff--;
          else
            E.cx--;
        }    
    }
    if (row) editorUpdateRow(row);
    E.dirty++;
}

/* Load the specified program in the editor memory and returns 0 on success
 * or 1 on error. */
static int editorOpen(char *filename) {
    FILE *fp;

    E.dirty = 0;
    free(E.filename);
    E.filename = strdup(filename);
    if (!E.filename) {
        perror("Unable to allocate file name");
        return 1;
    }

    fp = fopen(filename,"r");
    if (!fp) {
        if (errno != ENOENT) {
            perror("Unable to open file");
            return 1;
        }
        return 0;
    }

    char *line = NULL;
    size_t capacity = 0;
    size_t length = 0;
    int ch;

    /* Some Picolibc versions return zero at EOF from getline() and
     * leave the final unterminated line without a trailing NUL. */
    while ((ch = fgetc(fp)) != EOF) {
        if (length == capacity) {
            size_t next = capacity ? capacity * 2 : 128;
            char *grown = realloc(line, next);
            if (!grown) {
                free(line);
                fclose(fp);
                fprintf(stderr, "Not enough memory to read file\n");
                return 1;
            }
            line = grown;
            capacity = next;
        }

        if (ch == '\n') {
            if (length && line[length-1] == '\r') length--;
            editorInsertRow(E.numrows, line, length);
            length = 0;
        } else {
            line[length++] = ch;
        }
    }

    if (ferror(fp)) {
        perror("Unable to read file");
        free(line);
        fclose(fp);
        return 1;
    }

    if (length) {
        editorInsertRow(E.numrows, line, length);
    }
    free(line);
    fclose(fp);
    E.dirty = 0;
    return 0;
}

/* Save the current file on disk. Return 0 on success, 1 on error. */
static int editorSave(void) {
    int len;
    char *buf = editorRowsToString(&len);
    if (!buf) {
        editorSetStatusMessage("Not enough memory to save file");
        return 1;
    }

    int fd = open(E.filename, O_RDWR | O_CREAT | O_TRUNC, 0644);
    int error = 0;
    if (fd < 0) {
        error = errno ? errno : EIO;
    } else {
        ssize_t written = write(fd, buf, len);
        if (written != len) error = written < 0 ? (errno ? errno : EIO) : ENOSPC;

        // FatFs may report a failed flush only when closing the file.
        if (close(fd) < 0 && !error) error = errno ? errno : EIO;
    }
    free(buf);

    if (error) {
        editorSetStatusMessage("Can't save! I/O error: %s", strerror(error));
        return 1;
    }

    E.dirty = 0;
    editorSetStatusMessage("%d bytes written to file", len);
    return 0;
}

/* ============================= Terminal update ============================ */

/* We define a very simple "append buffer" structure, that is an heap
 * allocated string where we can append to. This is useful in order to
 * write all the escape sequences in a buffer and flush them to the standard
 * output in a single call, to avoid flickering effects. */
struct abuf {
    char *b;
    int len;
};

#define ABUF_INIT {NULL,0}

static void abAppend(struct abuf *ab, const char *s, int len) {
    char *new = realloc(ab->b,ab->len+len);

    if (new == NULL) return;
    memcpy(new+ab->len,s,len);
    ab->b = new;
    ab->len += len;
}

static void abFree(struct abuf *ab) {
    free(ab->b);
}


static void editorSetDisplayFileName()
{
    int len;

    if ((len=strlen(E.filename))>sizeof(E.display_filename)-1) {
       char buffer[255];
       char *token[5];
       int tcnt=0;

       strncpy(buffer,E.filename,sizeof(buffer));
       // Separate Path into segments, maximum 5
       token[0]=strtok(buffer,"/");
       while (tcnt<4 && token[tcnt]) {
         token[++tcnt]=strtok(NULL,"/");
       }
       if (tcnt<2) { // no complete path
         snprintf(E.display_filename,sizeof(E.display_filename),"%.17s...",E.filename);
       } else {
         // Right justify the filename if it is larger then 13 chars
         char *p=token[tcnt-1];
         len=strlen(p);
         if (len>13) p+=len-13;
         snprintf(E.display_filename,sizeof(E.display_filename),"/%.3s...%.13s",token[0],p);
       }
    } else {
      strcpy(E.display_filename,E.filename);
    }
}

/* This function writes the whole screen using VT100 escape characters
 * starting from the logical state of the editor in the global state 'E'. */
static void editorRefreshScreen(void) {
    int y;
    erow *r;
    char buf[32];
    struct abuf ab = ABUF_INIT;

    abAppend(&ab,"\x1b[?25l",6); /* Hide cursor. */
    if (!E.cursor_upate_only) {
        abAppend(&ab,"\x1b[H",3); /* Go home. */
        for (y = 0; y < E.screenrows; y++) {
            int filerow = E.rowoff+y;

            if (filerow >= E.numrows) {
                if (E.numrows == 0 && y == E.screenrows/3) {
                    char welcome[80];
                    int welcomelen = snprintf(welcome,sizeof(welcome),
                        "Kilo editor -- verison %s\x1b[0K\r\n", KILO_VERSION);
                    int padding = (E.screencols-welcomelen)/2;
                    if (padding) {
                        abAppend(&ab,"~",1);
                        padding--;
                    }
                    while(padding--) abAppend(&ab," ",1);
                    abAppend(&ab,welcome,welcomelen);
                } else {
                    abAppend(&ab,"~\x1b[0K\r\n",7);
                }
                continue;
            }

            r = &E.row[filerow];

            int len = r->rsize - E.coloff;
            int current_color = -1;
            if (len > 0) {
                if (len > E.screencols) len = E.screencols;
                char *c = r->render+E.coloff;
                unsigned char *hl = r->hl+E.coloff;
                int j;
                for (j = 0; j < len; j++) {
                    if (hl[j] == HL_NONPRINT) {
                        char sym;
                        abAppend(&ab,"\x1b[7m",4);
                        if (c[j] <= 26)
                            sym = '@'+c[j];
                        else
                            sym = '?';
                        abAppend(&ab,&sym,1);
                        abAppend(&ab,"\x1b[0m",4);
                    } else if (hl[j] == HL_NORMAL) {
                        if (current_color != -1) {
                            abAppend(&ab,"\x1b[39m",5);
                            current_color = -1;
                        }
                        abAppend(&ab,c+j,1);
                    } else {
                        int color = editorSyntaxToColor(hl[j]);
                        if (color != current_color) {
                            char buf[16];
                            int clen = snprintf(buf,sizeof(buf),"\x1b[%dm",color);
                            current_color = color;
                            abAppend(&ab,buf,clen);
                        }
                        abAppend(&ab,c+j,1);
                    }
                }
            }
            abAppend(&ab,"\x1b[39m",5);
            abAppend(&ab,"\x1b[0K",4);
            abAppend(&ab,"\r\n",2);
        }
    } else {
        // Position cursor at beginning of status line
        snprintf(buf,sizeof(buf),"\x1b[%d;%dH",E.screenrows+1,0);
        abAppend(&ab,buf,strlen(buf));
    }
    /* Create a two rows status. First row: */
    abAppend(&ab,"\x1b[0K",4);
    abAppend(&ab,"\x1b[7m",4);
    char status[80], rstatus[80];

    int len = snprintf(status, sizeof(status), "%.20s - %d lines %s",
        E.display_filename, E.numrows, E.dirty ? "(modified)" : "");
    int rlen = snprintf(rstatus, sizeof(rstatus),
        "%d/%d",E.rowoff+E.cy+1,E.numrows);
    if (len > E.screencols) len = E.screencols;
    abAppend(&ab,status,len);
    while(len < E.screencols) {
        if (E.screencols - len == rlen) {
            abAppend(&ab,rstatus,rlen);
            break;
        } else {
            abAppend(&ab," ",1);
            len++;
        }
    }
    abAppend(&ab,"\x1b[0m\r\n",6);

    /* Second row depends on E.statusmsg and the status message update time. */
    abAppend(&ab,"\x1b[0K",4);
    int msglen = strlen(E.statusmsg);
    if (msglen && __time(NULL)-E.statusmsg_time < 5)
        abAppend(&ab,E.statusmsg,msglen <= E.screencols ? msglen : E.screencols);

    /* Put cursor at its current position. Note that the horizontal position
     * at which the cursor is displayed may be different compared to 'E.cx'
     * because of TABs. */
    int j;
    int cx = 1;
    int filerow = E.rowoff+E.cy;
    erow *row = (filerow >= E.numrows) ? NULL : &E.row[filerow];
    if (row) {
        for (j = E.coloff; j < (E.cx+E.coloff); j++) {
            if (j < row->size && row->chars[j] == TAB) cx += 7-((cx)%8);
            cx++;
        }
    }
    snprintf(buf,sizeof(buf),"\x1b[%d;%dH",E.cy+1,cx);
    abAppend(&ab,buf,strlen(buf));
    abAppend(&ab,"\x1b[?25h",6); /* Show cursor. */
    term_putstr(ab.b,ab.len);
    abFree(&ab);
}

/* Set an editor status message for the second line of the status, at the
 * end of the screen. */
static void editorSetStatusMessage(const char *fmt, ...) {
    va_list ap;
    va_start(ap,fmt);
    vsnprintf(E.statusmsg,sizeof(E.statusmsg),fmt,ap);
    va_end(ap);
    E.statusmsg_time = __time(NULL);
}

/* =============================== Find mode ================================ */

#define KILO_QUERY_LEN 256

static void editorFind(int fd) {
    char query[KILO_QUERY_LEN+1] = {0};
    int qlen = 0;
    int last_match = -1; /* Last line where a match was found. -1 for none. */
    int find_next = 0; /* if 1 search next, if -1 search prev. */
    int saved_hl_line = -1;  /* No saved HL */
    char *saved_hl = NULL;

#define FIND_RESTORE_HL do { \
    if (saved_hl) { \
        memcpy(E.row[saved_hl_line].hl,saved_hl, E.row[saved_hl_line].rsize); \
        saved_hl = NULL; \
    } \
} while (0)

    /* Save the cursor position in order to restore it later. */
    int saved_cx = E.cx, saved_cy = E.cy;
    int saved_coloff = E.coloff, saved_rowoff = E.rowoff;

    while(1) {
        editorSetStatusMessage(
            "Search: %s (Use ESC/Arrows/Enter)", query);
        editorRefreshScreen();

        int c = editorReadKey(fd);
        if (c == DEL_KEY || c == CTRL_H || c == BACKSPACE) {
            if (qlen != 0) query[--qlen] = '\0';
            last_match = -1;
        } else if (c == ESC || c == ENTER) {
            if (c == ESC) {
                E.cx = saved_cx; E.cy = saved_cy;
                E.coloff = saved_coloff; E.rowoff = saved_rowoff;
            }
            FIND_RESTORE_HL;
            editorSetStatusMessage("");
            return;
        } else if (c == ARROW_RIGHT || c == ARROW_DOWN) {
            find_next = 1;
        } else if (c == ARROW_LEFT || c == ARROW_UP) {
            find_next = -1;
        } else if (isprint(c)) {
            if (qlen < KILO_QUERY_LEN) {
                query[qlen++] = c;
                query[qlen] = '\0';
                last_match = -1;
            }
        }

        /* Search occurrence. */
        if (last_match == -1) find_next = 1;
        if (find_next) {
            char *match = NULL;
            int match_offset = 0;
            int i, current = last_match;

            for (i = 0; i < E.numrows; i++) {
                current += find_next;
                if (current == -1) current = E.numrows-1;
                else if (current == E.numrows) current = 0;
                match = strstr(E.row[current].render,query);
                if (match) {
                    match_offset = match-E.row[current].render;
                    break;
                }
            }
            find_next = 0;

            /* Highlight */
            FIND_RESTORE_HL;

            if (match) {
                erow *row = &E.row[current];
                last_match = current;
                if (row->hl) {
                    saved_hl_line = current;
                    saved_hl = malloc(row->rsize);
                    memcpy(saved_hl,row->hl,row->rsize);
                    memset(row->hl+match_offset,HL_MATCH,qlen);
                }
                E.cy = 0;
                E.cx = match_offset;
                E.rowoff = current;
                E.coloff = 0;
                /* Scroll horizontally as needed. */
                if (E.cx > E.screencols) {
                    int diff = E.cx - E.screencols;
                    E.cx -= diff;
                    E.coloff += diff;
                }
            }
        }
    }
}

/* ========================= Editor events handling  ======================== */

/* Handle cursor position change because arrow keys were pressed. */
static void editorMoveCursor(int key) {
    int filerow = E.rowoff+E.cy;
    int filecol = E.coloff+E.cx;
    int rowlen;
    erow *row = (filerow >= E.numrows) ? NULL : &E.row[filerow];

    switch(key) {
    case ARROW_LEFT:
        if (E.cx == 0) {
            if (E.coloff) {
                E.coloff--;
            } else {
                if (filerow > 0) {
                    E.cy--;
                    E.cx = E.row[filerow-1].size;
                    if (E.cx > E.screencols-1) {
                        E.coloff = E.cx-E.screencols+1;
                        E.cx = E.screencols-1;
                    }
                }
            }
        } else {
            E.cx -= 1;
            E.cursor_upate_only = 1;
        }
        break;
    case ARROW_RIGHT:
        if (row && filecol < row->size) {
            if (E.cx == E.screencols-1) {
                E.coloff++;
            } else {
                E.cx += 1;
                E.cursor_upate_only = 1;
            }
        } else if (row && filecol == row->size) {
            E.cx = 0;
            E.coloff = 0;
            if (E.cy == E.screenrows-1) {
                E.rowoff++;
            } else {
                E.cy += 1;
                E.cursor_upate_only = 1;
            }
        }
        break;
    case ARROW_UP:
        if (E.cy == 0) {
            if (E.rowoff) E.rowoff--;
        } else {
            E.cy -= 1;
            E.cursor_upate_only = 1;
        }
        break;
    case ARROW_DOWN:
        if (filerow < E.numrows) {
            if (E.cy == E.screenrows-1) {
                E.rowoff++;
            } else {
                E.cy += 1;
                E.cursor_upate_only = 1;
            }
        }
        break;
    }
    /* Fix cx if the current line has not enough chars. */
    filerow = E.rowoff+E.cy;
    filecol = E.coloff+E.cx;
    row = (filerow >= E.numrows) ? NULL : &E.row[filerow];
    rowlen = row ? row->size : 0;
    if (filecol > rowlen) {
        E.cx -= filecol-rowlen;
        if (E.cx < 0) {
            E.coloff += E.cx;
            E.cx = 0;
        }
    }
}

/* Process events arriving from the standard input, which is, the user
 * is typing stuff on the terminal. */
#define KILO_QUIT_TIMES 3
static void editorProcessKeypress(int fd) {
    /* When the file is modified, requires Ctrl-q to be pressed N times
     * before actually quitting. */
    static int quit_times = KILO_QUIT_TIMES;

    int c = editorReadKey(fd);
    if ( c == KC_UNKNOWN ) return;

    E.cursor_upate_only = 0;

    switch(c) {
    case ENTER:         /* Enter */
        editorInsertNewline();
        break;
    case CTRL_C:        /* Ctrl-c */
        /* We ignore ctrl-c, it can't be so simple to lose the changes
         * to the edited file. */
        break;
    case CTRL_D:
       editorDelCurrentRow();
       break;
    case CTRL_Q:        /* Ctrl-q */
        /* Quit if the file was already saved. */
        if (E.dirty && quit_times) {
            editorSetStatusMessage("WARNING!!! File has unsaved changes. "
                "Press Ctrl-Q %d more times to quit.", quit_times);
            quit_times--;
            return;
        }
        global_quit=1; // set exit signal
        break;
    case CTRL_S:        /* Ctrl-s */
        editorSave();
        break;
    case CTRL_F:
        editorFind(fd);
        break;
    case BACKSPACE:     /* Backspace */
    case CTRL_H:        /* Ctrl-h */
        editorDelChar(true);
        break;
    case DEL_KEY:
        editorDelChar(false);
        break;
    case PAGE_UP:
    case PAGE_DOWN:
        if (c == PAGE_UP && E.cy != 0)
            E.cy = 0;
        else if (c == PAGE_DOWN && E.cy != E.screenrows-1)
            E.cy = E.screenrows-1;
        {
        int times = E.screenrows;
        while(times--)
            editorMoveCursor(c == PAGE_UP ? ARROW_UP:
                                            ARROW_DOWN);
        }
        break;

    case ARROW_UP:
    case ARROW_DOWN:
    case ARROW_LEFT:
    case ARROW_RIGHT:
        editorMoveCursor(c);
        break;
    case CTRL_L: /* ctrl+l, clear screen */
        /* Just refresht the line as side effect. */
        break;
    case ESC:
        /* Nothing to do for ESC in this mode. */
        break;
    case TAB_KEY:
        editorInsertChar(9);
        break;
    default:
        editorInsertChar(c);
        break;
    }

    quit_times = KILO_QUIT_TIMES; /* Reset it to the original value. */
}



static int   initEditor(void) {
    E.cx = 0;
    E.cy = 0;
    E.rowoff = 0;
    E.coloff = 0;
    E.numrows = 0;
    E.row = NULL;
    E.dirty = 0;
    E.filename = NULL;
    E.syntax = NULL;

    if (getWindowSize(STDIN_FILENO,STDOUT_FILENO,
                      &E.screenrows,&E.screencols) == -1)
    {
        perror("Unable to query the screen for size (columns / rows)");
        return -1;
    }
    E.screenrows -= 2; /* Get room for status bar. */
    term_clrscr();
    return 0;
}

static void editorFreeBuffer(void) {
    for (int i = 0; i < E.numrows; i++) {
        editorFreeRow(&E.row[i]);
    }
    free(E.row);
    free(E.filename);
}

int kilo_main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr,"Usage: edit <filename>\n");
       return -1;
    }

    if (initEditor()==-1) return -1;

    global_quit=0;


    editorSelectSyntaxHighlight(argv[1]);
    if (editorOpen(argv[1])!=0) {
        editorFreeBuffer();
        return -1;
    };
    editorSetDisplayFileName();
    //enableRawMode(STDIN_FILENO);
    editorSetStatusMessage(
        "HELP: Ctrl-S = save | Ctrl-Q = quit | Ctrl-F = find | Ctrl-D = delete line");
    E.cursor_upate_only=0;
    while(!global_quit) {
        editorRefreshScreen();
        editorProcessKeypress(STDIN_FILENO);
    }
    editorFreeBuffer();
    term_clrscr();
    return 0;
}
#endif 